#include "capture.hpp"
#include "capture_math_abi.hpp"
#include "desktop.hpp"
#include "platform_workflow.hpp"
#include "windows_compat.hpp"
#include <QTransform>
#include <QtCore/qfloat16.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <optional>
#include <wrl/client.h>
#ifndef OKWW_WINDOWS7
#include <roapi.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <dwmapi.h>
#include <wrl/wrappers/corewrappers.h>
#endif

namespace okww {
using Microsoft::WRL::ComPtr;
namespace {

struct FramePacer {
    HANDLE timer = nullptr;
    FramePacer();
    ~FramePacer();
    void wait(std::chrono::steady_clock::time_point deadline, const std::atomic<bool> &stop);
};
struct DesktopPacerSdk {
    FramePacer &p;
    std::chrono::steady_clock::time_point deadline{};
    const std::atomic<bool> *stop = nullptr;
    i64 remaining = 0;
    LARGE_INTEGER due{};
    void operator()(rust::WorkflowOp op, const double *, double *out) {
        switch (op) {
        case rust::WorkflowOp::DesktopPacerCreateTimer:
            p.timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                             TIMER_ALL_ACCESS);
            break;
        case rust::WorkflowOp::DesktopPacerHasTimer:
            out[0] = p.timer != nullptr;
            break;
        case rust::WorkflowOp::DesktopPacerCloseTimer:
            CloseHandle(p.timer);
            break;
        case rust::WorkflowOp::DesktopPacerReadRemaining:
            remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline -
                                                                             std::chrono::steady_clock::now())
                            .count();
            break;
        case rust::WorkflowOp::DesktopPacerPositiveRemaining:
            out[0] = remaining > 0;
            break;
        case rust::WorkflowOp::DesktopPacerStopped:
            out[0] = bool(*stop);
            break;
        case rust::WorkflowOp::DesktopPacerPrepareDue:
            due.QuadPart = rust::okww_rs_capture_timer_due(remaining);
            break;
        case rust::WorkflowOp::DesktopPacerSetTimer:
            out[0] = SetWaitableTimer(p.timer, &due, 0, nullptr, nullptr, FALSE) != 0;
            break;
        case rust::WorkflowOp::DesktopPacerWaitTimer:
            out[0] = WaitForSingleObject(p.timer, 20);
            break;
        case rust::WorkflowOp::DesktopPacerBeforeDeadline:
            out[0] = std::chrono::steady_clock::now() < deadline;
            break;
        case rust::WorkflowOp::DesktopPacerSleep:
            std::this_thread::sleep_until(
                std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(20)));
            break;
        case rust::WorkflowOp::DesktopPacerFailure:
            fail("截图帧率定时器等待失败");
            break;
        default:
            fail("Rust 桌面采集定时器宿主无效");
        }
    }
};
FramePacer::FramePacer() {
    DesktopPacerSdk sdk{*this};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopPacerCreate, {}, sdk);
}
FramePacer::~FramePacer() {
    DesktopPacerSdk sdk{*this};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopPacerDestroy, {}, sdk);
}
void FramePacer::wait(std::chrono::steady_clock::time_point deadline, const std::atomic<bool> &stop) {
    DesktopPacerSdk sdk{*this, deadline, &stop};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopPacerWait, {}, sdk);
}
struct GdiFrame {
    HDC screen = nullptr, dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    void *data = nullptr;
    QSize size;
    GdiFrame();
    ~GdiFrame();
    void resize(QSize wanted);
};
struct DesktopGdiSdk {
    GdiFrame &g;
    QSize wanted;
    void operator()(rust::WorkflowOp op, const double *a, double *out) {
        switch (op) {
        case rust::WorkflowOp::DesktopGdiGetScreen:
            g.screen = GetDC(nullptr);
            break;
        case rust::WorkflowOp::DesktopGdiHasScreen:
            out[0] = g.screen != nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiCreateDc:
            g.dc = CreateCompatibleDC(g.screen);
            break;
        case rust::WorkflowOp::DesktopGdiHasDc:
            out[0] = g.dc != nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiHasOld:
            out[0] = g.old != nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiRestoreOld:
            SelectObject(g.dc, g.old);
            break;
        case rust::WorkflowOp::DesktopGdiClearOld:
            g.old = nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiHasBitmap:
            out[0] = g.bitmap != nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiDeleteBitmap:
            DeleteObject(g.bitmap);
            break;
        case rust::WorkflowOp::DesktopGdiClearBitmap:
            g.bitmap = nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiDeleteDc:
            DeleteDC(g.dc);
            break;
        case rust::WorkflowOp::DesktopGdiReleaseScreen:
            ReleaseDC(nullptr, g.screen);
            break;
        case rust::WorkflowOp::DesktopGdiSameSize:
            out[0] = g.size == wanted;
            break;
        case rust::WorkflowOp::DesktopGdiCreateBitmap: {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = wanted.width();
            info.bmiHeader.biHeight = -wanted.height();
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            g.bitmap = CreateDIBSection(g.screen, &info, DIB_RGB_COLORS, &g.data, nullptr, 0);
            break;
        }
        case rust::WorkflowOp::DesktopGdiHasData:
            out[0] = g.data != nullptr;
            break;
        case rust::WorkflowOp::DesktopGdiSelectBitmap:
            g.old = SelectObject(g.dc, g.bitmap);
            break;
        case rust::WorkflowOp::DesktopGdiSetSize:
            g.size = wanted;
            break;
        case rust::WorkflowOp::DesktopGdiFailure:
            if (a[0] == 0)
                fail("无法创建 Win32 截图上下文");
            else
                fail("Win32 截图缓冲区分配失败");
            break;
        default:
            fail("Rust Win32 截图缓冲区宿主无效");
        }
    }
};
GdiFrame::GdiFrame() {
    DesktopGdiSdk sdk{*this, {}};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopGdiCreate, {}, sdk);
}
GdiFrame::~GdiFrame() {
    DesktopGdiSdk sdk{*this, {}};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopGdiDestroy, {}, sdk);
}
void GdiFrame::resize(QSize wanted) {
    DesktopGdiSdk sdk{*this, wanted};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopGdiResize, {}, sdk);
}

struct Duplication {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> output;
    ComPtr<ID3D11Texture2D> staging;
    QRect bounds;
    QRect lastRegion;
    DXGI_MODE_ROTATION rotation = DXGI_MODE_ROTATION_IDENTITY;
    QImage last;
    explicit Duplication(QRect target);
    QImage frame(QRect target, bool &changed);
};
struct DesktopDuplicationSdk {
    Duplication &d;
    QRect target;
    bool *changed = nullptr;
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput> selected, candidate;
    DXGI_OUTPUT_DESC outputDesc{};
    QRect screen;
    ComPtr<IDXGIOutput1> output1;
    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> resource;
    HRESULT acquired = S_OK;
    struct Release {
        IDXGIOutputDuplication *output;
        ~Release() { output->ReleaseFrame(); }
    };
    std::optional<Release> release;
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc{}, wanted{}, current{};
    QRect crop;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    struct Unmap {
        ID3D11DeviceContext *context;
        ID3D11Texture2D *texture;
        ~Unmap() { context->Unmap(texture, 0); }
    };
    std::optional<Unmap> unmap;
    QImage image;
    void operator()(rust::WorkflowOp op, const double *a, double *out) {
        switch (op) {
        case rust::WorkflowOp::DesktopDupCreateFactory:
            hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI 初始化失败");
            break;
        case rust::WorkflowOp::DesktopDupNextAdapter:
            out[0] = factory->EnumAdapters1(UINT(a[0]), &adapter) != DXGI_ERROR_NOT_FOUND;
            break;
        case rust::WorkflowOp::DesktopDupNextOutput:
            out[0] = adapter->EnumOutputs(UINT(a[0]), &candidate) != DXGI_ERROR_NOT_FOUND;
            break;
        case rust::WorkflowOp::DesktopDupOutputDesc:
            outputDesc = {};
            hr(candidate->GetDesc(&outputDesc), "读取 DXGI 显示器失败");
            break;
        case rust::WorkflowOp::DesktopDupScreenRect: {
            const auto &r = outputDesc.DesktopCoordinates;
            screen = QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
            break;
        }
        case rust::WorkflowOp::DesktopDupAttached:
            out[0] = outputDesc.AttachedToDesktop != 0;
            break;
        case rust::WorkflowOp::DesktopDupContainsTarget:
            out[0] = screen.contains(target);
            break;
        case rust::WorkflowOp::DesktopDupSelectOutput:
            selected = candidate;
            break;
        case rust::WorkflowOp::DesktopDupStoreBounds:
            d.bounds = screen;
            break;
        case rust::WorkflowOp::DesktopDupStoreRotation:
            d.rotation = outputDesc.Rotation;
            break;
        case rust::WorkflowOp::DesktopDupResetCandidate:
            candidate.Reset();
            break;
        case rust::WorkflowOp::DesktopDupHasSelected:
            out[0] = bool(selected);
            break;
        case rust::WorkflowOp::DesktopDupResetAdapter:
            adapter.Reset();
            break;
        case rust::WorkflowOp::DesktopDupCreateDevice:
            hr(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                 D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &d.device,
                                 nullptr, &d.context),
               "创建 DXGI 采集设备失败");
            break;
        case rust::WorkflowOp::DesktopDupOutputInterface:
            hr(selected.As(&output1), "显示器不支持 DXGI 桌面复制");
            break;
        case rust::WorkflowOp::DesktopDupDuplicateOutput:
            hr(output1->DuplicateOutput(d.device.Get(), &d.output),
               "DXGI 桌面复制不可用，请检查桌面会话与显示器后重新连接");
            break;
        case rust::WorkflowOp::DesktopDupFailure:
            if (a[0] == 0)
                fail("DXGI 目标需完整位于同一显示器内，请移动窗口后重新连接");
            else
                fail("目标窗口移出了 DXGI 显示器，请重新连接");
            break;
        case rust::WorkflowOp::DesktopDupClearChanged:
            *changed = false;
            break;
        case rust::WorkflowOp::DesktopDupBoundsContain:
            out[0] = d.bounds.contains(target);
            break;
        case rust::WorkflowOp::DesktopDupAcquire:
            acquired = d.output->AcquireNextFrame(0, &info, &resource);
            break;
        case rust::WorkflowOp::DesktopDupAcquireTimeout:
            out[0] = acquired == DXGI_ERROR_WAIT_TIMEOUT;
            break;
        case rust::WorkflowOp::DesktopDupCheckAcquire:
            hr(acquired, "DXGI 采集已中断，请重新连接（桌面切换或显示模式改变）");
            break;
        case rust::WorkflowOp::DesktopDupReleaseGuard:
            release.emplace(d.output.Get());
            break;
        case rust::WorkflowOp::DesktopDupLastNull:
            out[0] = d.last.isNull();
            break;
        case rust::WorkflowOp::DesktopDupPointerOnly:
            out[0] = info.LastPresentTime.QuadPart == 0;
            break;
        case rust::WorkflowOp::DesktopDupTextureInterface:
            hr(resource.As(&texture), "DXGI 图像纹理不可用");
            break;
        case rust::WorkflowOp::DesktopDupTextureDesc:
            texture->GetDesc(&desc);
            break;
        case rust::WorkflowOp::DesktopDupRotation:
            out[0] = d.rotation;
            break;
        case rust::WorkflowOp::DesktopDupCrop:
            crop = target.translated(-d.bounds.topLeft());
            break;
        case rust::WorkflowOp::DesktopDupWantedDesc:
            wanted = desc;
            wanted.Width = a[0] != 0 ? desc.Width : UINT(crop.width());
            wanted.Height = a[0] != 0 ? desc.Height : UINT(crop.height());
            wanted.BindFlags = 0;
            wanted.MiscFlags = 0;
            wanted.Usage = D3D11_USAGE_STAGING;
            wanted.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            break;
        case rust::WorkflowOp::DesktopDupHasStaging:
            out[0] = bool(d.staging);
            break;
        case rust::WorkflowOp::DesktopDupCurrentDesc:
            d.staging->GetDesc(&current);
            break;
        case rust::WorkflowOp::DesktopDupSameWidth:
            out[0] = current.Width == wanted.Width;
            break;
        case rust::WorkflowOp::DesktopDupSameHeight:
            out[0] = current.Height == wanted.Height;
            break;
        case rust::WorkflowOp::DesktopDupSameFormat:
            out[0] = current.Format == wanted.Format;
            break;
        case rust::WorkflowOp::DesktopDupResetStaging:
            d.staging.Reset();
            break;
        case rust::WorkflowOp::DesktopDupCreateStaging:
            hr(d.device->CreateTexture2D(&wanted, nullptr, &d.staging), "DXGI 读取缓冲区分配失败");
            break;
        case rust::WorkflowOp::DesktopDupCopyResource:
            d.context->CopyResource(d.staging.Get(), texture.Get());
            break;
        case rust::WorkflowOp::DesktopDupCopyRegion: {
            D3D11_BOX box{UINT(crop.left()),
                          UINT(crop.top()),
                          0,
                          UINT(crop.x() + crop.width()),
                          UINT(crop.y() + crop.height()),
                          1};
            d.context->CopySubresourceRegion(d.staging.Get(), 0, 0, 0, 0, texture.Get(), 0, &box);
            break;
        }
        case rust::WorkflowOp::DesktopDupMap:
            hr(d.context->Map(d.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "DXGI 图像读取失败");
            break;
        case rust::WorkflowOp::DesktopDupUnmapGuard:
            unmap.emplace(d.context.Get(), d.staging.Get());
            break;
        case rust::WorkflowOp::DesktopDupBorrowImage:
            image = QImage(static_cast<uchar *>(mapped.pData), int(wanted.Width), int(wanted.Height),
                           int(mapped.RowPitch), QImage::Format_RGB32);
            break;
        case rust::WorkflowOp::DesktopDupCopyRotated:
            d.last = image.transformed(QTransform().rotate(a[0])).copy(crop);
            break;
        case rust::WorkflowOp::DesktopDupCopyImage:
            d.last = image.copy();
            break;
        case rust::WorkflowOp::DesktopDupSetChanged:
            *changed = true;
            break;
        default:
            fail("Rust DXGI 桌面复制宿主无效");
        }
    }
};
Duplication::Duplication(QRect target) {
    DesktopDuplicationSdk sdk{*this, target};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopDuplicationCreate, {}, sdk);
}
QImage Duplication::frame(QRect target, bool &changed) {
    if (target != lastRegion) {
        last = QImage{};
        lastRegion = target;
    }
    DesktopDuplicationSdk sdk{*this, target, &changed};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopDuplicationFrame, {}, sdk);
    return last;
}

#ifndef OKWW_WINDOWS7
namespace wgc = ABI::Windows::Graphics::Capture;
namespace directx = ABI::Windows::Graphics::DirectX;
using Microsoft::WRL::Wrappers::HStringReference;

// A window capture session can restart compositor updates when Desktop Duplication
// opens successfully but receives no images. Its frames never enter the task pipeline.
class DxgiCompositionAssist {
    bool apartmentReady_ = false;
    ComPtr<wgc::IDirect3D11CaptureFramePool> pool_;
    ComPtr<wgc::IGraphicsCaptureSession> session_;

  public:
    DxgiCompositionAssist() = default;
    DxgiCompositionAssist(const DxgiCompositionAssist &) = delete;
    DxgiCompositionAssist &operator=(const DxgiCompositionAssist &) = delete;
    ~DxgiCompositionAssist() {
        ComPtr<ABI::Windows::Foundation::IClosable> closable;
        if (session_ && SUCCEEDED(session_.As(&closable))) closable->Close();
        closable.Reset();
        session_.Reset();
        if (pool_ && SUCCEEDED(pool_.As(&closable))) closable->Close();
        closable.Reset();
        pool_.Reset();
        if (apartmentReady_) RoUninitialize();
    }

    bool start(HWND window, const ComPtr<ID3D11Device> &duplicationDevice) {
        if (!duplicationDevice || !IsWindowVisible(window) || IsIconic(window)) return false;
        apartmentReady_ = SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED));
        if (!apartmentReady_) return false;

        ComPtr<IGraphicsCaptureItemInterop> itemFactory;
        ComPtr<wgc::IGraphicsCaptureItem> item;
        ABI::Windows::Graphics::SizeInt32 size{};
        if (FAILED(RoGetActivationFactory(
                HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(),
                IID_PPV_ARGS(&itemFactory))) ||
            FAILED(itemFactory->CreateForWindow(window, IID_PPV_ARGS(&item))) ||
            FAILED(item->get_Size(&size)) || size.Width <= 0 || size.Height <= 0)
            return false;

        ComPtr<IDXGIDevice> duplicationDxgi, captureDxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<ID3D11Device> captureDevice;
        ComPtr<IInspectable> inspectable;
        ComPtr<directx::Direct3D11::IDirect3DDevice> device;
        if (FAILED(duplicationDevice.As(&duplicationDxgi)) || FAILED(duplicationDxgi->GetAdapter(&adapter)) ||
            FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                     D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
                                     &captureDevice, nullptr, nullptr)) ||
            FAILED(captureDevice.As(&captureDxgi)) ||
            FAILED(CreateDirect3D11DeviceFromDXGIDevice(captureDxgi.Get(), &inspectable)) ||
            FAILED(inspectable.As(&device)))
            return false;

        ComPtr<wgc::IDirect3D11CaptureFramePoolStatics2> poolFactory;
        return SUCCEEDED(RoGetActivationFactory(
                   HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(),
                   IID_PPV_ARGS(&poolFactory))) &&
               SUCCEEDED(poolFactory->CreateFreeThreaded(device.Get(),
                   directx::DirectXPixelFormat_B8G8R8A8UIntNormalized, 2, size, &pool_)) &&
               SUCCEEDED(pool_->CreateCaptureSession(item.Get(), &session_)) &&
               SUCCEEDED(session_->StartCapture());
    }

    bool discardFrame() const {
        ComPtr<wgc::IDirect3D11CaptureFrame> frame;
        return SUCCEEDED(pool_->TryGetNextFrame(&frame));
    }
};

class OriginalWindowCapture {
    bool initialized_ = false;
    bool hdr_;
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<directx::Direct3D11::IDirect3DDevice> interopDevice_;
    ComPtr<wgc::IDirect3D11CaptureFramePool> pool_;
    ComPtr<wgc::IGraphicsCaptureSession> session_;
    ComPtr<ID3D11Texture2D> staging_;
    ABI::Windows::Graphics::SizeInt32 size_{};

    auto format() const {
        return hdr_ ? directx::DirectXPixelFormat_R16G16B16A16Float
                    : directx::DirectXPixelFormat_B8G8R8A8UIntNormalized;
    }
    static void check(HRESULT status, const QString &operation) {
        if (FAILED(status))
            fail(operation + QString("（0x%1）").arg(quint32(status), 8, 16, QLatin1Char('0')));
    }

  public:
    explicit OriginalWindowCapture(bool hdr) : hdr_(hdr) {}
    ~OriginalWindowCapture() {
        ComPtr<ABI::Windows::Foundation::IClosable> closable;
        if (session_ && SUCCEEDED(session_.As(&closable))) closable->Close();
        closable.Reset();
        if (pool_ && SUCCEEDED(pool_.As(&closable))) closable->Close();
        session_.Reset(); pool_.Reset(); interopDevice_.Reset();
        if (initialized_) RoUninitialize();
    }
    void start(HWND window) {
        check(RoInitialize(RO_INIT_MULTITHREADED), "WGC 初始化失败");
        initialized_ = true;
        ComPtr<IGraphicsCaptureItemInterop> factory;
        check(RoGetActivationFactory(
                  HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(),
                  IID_PPV_ARGS(&factory)), "WGC 窗口捕获不可用");
        ComPtr<wgc::IGraphicsCaptureItem> item;
        check(factory->CreateForWindow(window, IID_PPV_ARGS(&item)), "WGC 无法捕获所选窗口");
        check(item->get_Size(&size_), "WGC 无法读取窗口尺寸");
        check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_),
              "WGC 无法创建 Direct3D 设备");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IInspectable> inspectable;
        check(device_.As(&dxgi), "WGC 无法取得 DXGI 设备");
        check(CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), &inspectable), "WGC 无法包装 Direct3D 设备");
        check(inspectable.As(&interopDevice_), "WGC 无法取得 Direct3D 接口");
        ComPtr<wgc::IDirect3D11CaptureFramePoolStatics2> poolFactory;
        check(RoGetActivationFactory(
                  HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(),
                  IID_PPV_ARGS(&poolFactory)), "WGC 帧池不可用");
        check(poolFactory->CreateFreeThreaded(interopDevice_.Get(), format(), 2, size_, &pool_), "WGC 帧池创建失败");
        check(pool_->CreateCaptureSession(item.Get(), &session_), "WGC 会话创建失败");
        ComPtr<wgc::IGraphicsCaptureSession2> options;
        if (SUCCEEDED(session_.As(&options))) options->put_IsCursorCaptureEnabled(false);
        check(session_->StartCapture(), "WGC 无法开始捕获");
    }
    QImage frame(HWND window, const QRect &client) {
        ComPtr<wgc::IDirect3D11CaptureFrame> frame;
        check(pool_->TryGetNextFrame(&frame), "WGC 读取帧失败");
        if (!frame) return {};
        ABI::Windows::Graphics::SizeInt32 size{};
        check(frame->get_ContentSize(&size), "WGC 无法读取画面尺寸");
        if (size.Width <= 0 || size.Height <= 0)
            return {};
        if (size.Width != size_.Width || size.Height != size_.Height) {
            frame.Reset();
            check(pool_->Recreate(interopDevice_.Get(), format(), 2, size), "WGC 帧池尺寸更新失败");
            size_ = size;
            staging_.Reset();
            return {};
        }
        if (size.Width < client.width() || size.Height < client.height())
            return {};
        RECT bounds{};
        // WGC clips invisible resize borders from the capture item.
        if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))))
            GetWindowRect(window, &bounds);
        const int x = size.Width == client.width() ? 0 : client.x() - bounds.left;
        const int y = size.Height == client.height() ? 0 : client.y() - bounds.top;
        if (x < 0 || y < 0 || x + client.width() > size.Width || y + client.height() > size.Height)
            return {};
        ComPtr<directx::Direct3D11::IDirect3DSurface> surface;
        check(frame->get_Surface(&surface), "WGC 无法读取画面表面");
        ComPtr<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
        check(surface.As(&access), "WGC 无法取得画面接口");
        ComPtr<ID3D11Texture2D> texture;
        check(access->GetInterface(IID_PPV_ARGS(&texture)), "WGC 无法取得画面纹理");
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if (UINT(x + client.width()) > desc.Width || UINT(y + client.height()) > desc.Height)
            return {};
        D3D11_TEXTURE2D_DESC stagingDesc{};
        if (staging_) staging_->GetDesc(&stagingDesc);
        if (!staging_ || stagingDesc.Width != UINT(client.width()) || stagingDesc.Height != UINT(client.height())) {
            staging_.Reset();
            desc.Width = client.width(); desc.Height = client.height();
            desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.MiscFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            check(device_->CreateTexture2D(&desc, nullptr, &staging_), "WGC 无法创建读回缓冲");
        }
        QImage image(client.size(), QImage::Format_RGB32);
        if (image.isNull()) fail("WGC 画面缓冲分配失败");
        const D3D11_BOX area{UINT(x), UINT(y), 0, UINT(x + client.width()), UINT(y + client.height()), 1};
        context_->CopySubresourceRegion(staging_.Get(), 0, 0, 0, 0, texture.Get(), 0, &area);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(context_->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped), "WGC 纹理读回失败");
        for (int row = 0; row < image.height(); ++row) {
            const auto *src = static_cast<const uchar *>(mapped.pData) + size_t(row) * mapped.RowPitch;
            auto *dst = image.scanLine(row);
            if (!hdr_) {
                memcpy(dst, src, size_t(image.width()) * 4);
                continue;
            }
            const auto &table = hdrTable();
            const auto *rgba = reinterpret_cast<const uint16_t *>(src);
            for (int col = 0; col < image.width(); ++col, rgba += 4, dst += 4) {
                dst[0] = table[rgba[2]];
                dst[1] = table[rgba[1]];
                dst[2] = table[rgba[0]];
                dst[3] = 255;
            }
        }
        context_->Unmap(staging_.Get(), 0);
        return image;
    }

  private:
    // ok-script WGC_HDR uses quarter exposure and Chilliant's sRGB approximation.
    static const std::array<uint8_t, 65536> &hdrTable() {
        static const auto table = [] {
            std::array<uint8_t, 65536> result{};
            for (unsigned bits = 0; bits < result.size(); ++bits) {
                qfloat16 sample{};
                const uint16_t encoded = uint16_t(bits);
                memcpy(&sample, &encoded, sizeof(encoded));
                const float linear = std::isnan(float(sample)) ? 0.f : std::clamp(float(sample) * .25f, 0.f, 1.f);
                const float root = std::sqrt(linear), fourth = std::sqrt(root);
                const float srgb = .662002687f * root + .684122060f * fourth
                                 - .323583601f * std::sqrt(fourth) - .022541147f * linear;
                result[bits] = uint8_t(std::lround(std::clamp(srgb, 0.f, 1.f) * 255.f));
            }
            return result;
        }();
        return table;
    }
};
#endif

} // namespace

bool isBlackDesktopFrame(const QImage &image) {
    if (image.isNull() || image.format() != QImage::Format_RGB32)
        return false;
    const auto row = [&](int y) { return reinterpret_cast<const QRgb *>(image.constScanLine(y)); };
    constexpr QRgb colorMask = 0x00ffffff;
    for (int y = 1; y <= 7; ++y)
        for (int x = 1; x <= 7; ++x)
            if ((row(y * image.height() / 8)[x * image.width() / 8] & colorMask) != 0)
                return false;
    // A sparse sample can miss status text on a dark loading screen.
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if ((row(y)[x] & colorMask) != 0)
                return false;
    return true;
}

void Capture::runOriginalWindow() {
#ifndef OKWW_WINDOWS7
    struct DpiGuard {
        DPI_AWARENESS_CONTEXT previous =
            wincompat::setThreadDpiContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ~DpiGuard() { if (previous) wincompat::setThreadDpiContext(previous); }
    } dpi;
    const QString requested = config_.s("original_pc.capture");
    QStringList methods{"WGC", "WGC_HDR", "BitBlt_RenderFull"};
    if (methods.removeOne(requested)) methods.prepend(requested);
    FramePacer pacer;
    QJsonObject window;
    std::optional<DesktopTarget> target;
    std::unique_ptr<OriginalWindowCapture> wgc;
    std::unique_ptr<GdiFrame> gdi;
    int method = 0;
    i64 probe = 0, frameDeadline = 0;
    constexpr i64 firstFrame = 1500000000LL;
    {
        std::lock_guard lock(mutex_);
        negotiatedFps_ = 60;
    }
    while (!stop_) {
        const auto began = std::chrono::steady_clock::now();
        if (nowNs() >= probe) {
            probe = nowNs() + 500000000LL;
            const auto candidate = originalGameWindow();
            if (candidate != window) {
                window = candidate;
                target.reset();
                wgc.reset();
                gdi.reset();
                method = 0;
                frameDeadline = 0;
                {
                    std::lock_guard lock(mutex_);
                    originalWindow_ = {};
                    originalBackend_ = {};
                }
                desktopRecovery("正在连接鸣潮窗口");
            }
        }
        if (window.isEmpty()) {
            desktopRecovery("等待鸣潮游戏窗口，请启动游戏或恢复窗口");
        } else {
            try {
                if (!target) target.emplace(window);
                const QRect client = target->rect();
                const HWND hwnd = target->window();
                if (client.width() > 8192 || client.height() > 8192)
                    fail("鸣潮窗口尺寸超出采集范围");
                if (!isGameLauncher(window) &&
                    (client.width() < 1280 || client.height() < 720 ||
                     std::abs(client.width() * 9 - client.height() * 16) > 16))
                    fail("请将游戏客户区调整为 16:9，至少 1280 × 720");
                const auto backend = methods.at(method);
                if (!frameDeadline) frameDeadline = nowNs() + firstFrame;
                QImage image;
                if (backend == "BitBlt_RenderFull") {
                    if (!gdi) gdi = std::make_unique<GdiFrame>();
                    gdi->resize(client.size());
                    constexpr UINT renderFull = 2;
                    if (PrintWindow(hwnd, gdi->dc, PW_CLIENTONLY | renderFull)) {
                        GdiFlush();
                        image = QImage(static_cast<const uchar *>(gdi->data), client.width(),
                                       client.height(), client.width() * 4, QImage::Format_RGB32);
                    }
                } else {
                    if (!wgc) {
                        wgc = std::make_unique<OriginalWindowCapture>(backend == "WGC_HDR");
                        wgc->start(hwnd);
                    }
                    image = wgc->frame(hwnd, client);
                }
                if (!image.isNull() && !isBlackDesktopFrame(image)) {
                    // Publish the identity before the first frame becomes visible to input.
                    {
                        std::lock_guard lock(mutex_);
                        originalWindow_ = window;
                        originalBackend_ = backend;
                    }
                    publish(image.constBits(), size_t(image.sizeInBytes()), image.width(), image.height(),
                            int(image.bytesPerLine()), PixelFormat::BGRA32, false, nowNs());
                    desktopRecovery({});
                    frameDeadline = nowNs() + firstFrame;
                } else if (image.isNull() && originalWindow() == window && backend != "BitBlt_RenderFull" &&
                           !IsHungAppWindow(hwnd)) {
                    // WGC may skip updates while the window is stationary.
                    verifyUnchangedDesktop(nowNs());
                } else if (nowNs() >= frameDeadline) {
                    fail(backend + " 未收到有效窗口画面");
                }
            } catch (const std::exception &error) {
                {
                    std::lock_guard lock(mutex_);
                    originalWindow_ = {};
                }
                desktopRecovery(errorText(error));
                target.reset();
                wgc.reset();
                gdi.reset();
                method = (method + 1) % methods.size();
                frameDeadline = 0;
                pacer.wait(began + std::chrono::milliseconds(100), stop_);
            }
        }
        pacer.wait(began + std::chrono::milliseconds(16), stop_);
    }
#else
    fail("此构建不支持原版单机模式");
#endif
}

struct CaptureDesktopRunSdk {
    Capture &c;
    DPI_AWARENESS_CONTEXT previousDpi = nullptr;
    struct RestoreDpi {
        DPI_AWARENESS_CONTEXT context;
        ~RestoreDpi() {
            if (context)
                wincompat::setThreadDpiContext(context);
        }
    };
    std::optional<RestoreDpi> restore;
    QJsonObject identity;
    std::optional<DesktopTarget> target;
    QRect initial, lastWindowRect;
    bool trackWindow = false, resizeSupported = false;
    std::unique_ptr<Duplication> duplication;
    std::unique_ptr<GdiFrame> gdi;
    std::chrono::nanoseconds interval{};
    std::optional<FramePacer> pacer;
    std::chrono::steady_clock::time_point next{};
    std::optional<std::chrono::steady_clock::time_point> missingFrameSince;
    int firstFrameTimeouts = 0;
    i64 recoveryBegan = 0;
    QRect rect;
    bool changed = false, remoteWindow = false, cachedBlack = false;
    QImage image;
#ifndef OKWW_WINDOWS7
    std::unique_ptr<DxgiCompositionAssist> compositionAssist;
    bool compositionAssistAttempted = false;
#endif

    ~CaptureDesktopRunSdk() { stopCompositionAssist(); }

    void stopCompositionAssist() {
#ifndef OKWW_WINDOWS7
        if (!compositionAssist) return;
        compositionAssist.reset();
        std::lock_guard lock(c.mutex_);
        c.usingDxgiCompositionAssist_ = false;
#endif
    }

    void tryCompositionAssist() {
#ifndef OKWW_WINDOWS7
        if (compositionAssistAttempted || identity["kind"] != "window" || !target->window() ||
            c.config_.s("capture.recognition_mode") != "remote")
            return;
        compositionAssistAttempted = true;
        auto assist = std::make_unique<DxgiCompositionAssist>();
        if (!assist->start(target->window(), duplication->device)) return;
        compositionAssist = std::move(assist);
        {
            std::lock_guard lock(c.mutex_);
            c.usingDxgiCompositionAssist_ = true;
        }
        c.desktopRecovery("DXGI 未收到画面，正在恢复远程窗口合成");
#endif
    }

    void operator()(rust::WorkflowOp op, const double *a, double *out, const std::exception_ptr &error) {
        switch (op) {
        case rust::WorkflowOp::DesktopRunSetDpi:
            previousDpi = wincompat::setThreadDpiContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            break;
        case rust::WorkflowOp::DesktopRunDpiGuard:
            restore.emplace(previousDpi);
            break;
        case rust::WorkflowOp::DesktopRunIsDxgi:
            out[0] = c.config_.s("capture.local_backend") == "DXGI";
            break;
        case rust::WorkflowOp::DesktopRunIdentity:
            identity = desktopCaptureTarget(c.config_);
            break;
        case rust::WorkflowOp::DesktopRunTarget:
            target.emplace(identity);
            trackWindow = tracksDesktopCaptureWindow(c.config_);
            remoteWindow = identity["kind"] == "window" && c.config_.s("capture.recognition_mode") == "remote";
            break;
        case rust::WorkflowOp::DesktopRunInitialRect:
            initial = target->rect();
            lastWindowRect = initial;
            break;
        case rust::WorkflowOp::DesktopRunInitialSize:
            out[0] = initial.width();
            out[1] = initial.height();
            break;
        case rust::WorkflowOp::DesktopRunFollowRefresh:
            out[0] = c.config_.b("capture.dxgi_follow_refresh");
            break;
        case rust::WorkflowOp::DesktopRunDisplayRate:
            if(identity["kind"]=="window") {
                RECT bounds{initial.left(),initial.top(),initial.right()+1,initial.bottom()+1};
                MONITORINFOEXW monitor{};monitor.cbSize=sizeof(monitor);
                if(!GetMonitorInfoW(MonitorFromRect(&bounds,MONITOR_DEFAULTTONEAREST),&monitor))
                    fail("无法读取采集窗口所在显示器");
                c.negotiatedFps_=displayRefreshRate(QString::fromWCharArray(monitor.szDevice));
            } else c.negotiatedFps_ = displayRefreshRate(identity["id"].toString());
            break;
        case rust::WorkflowOp::DesktopRunConfiguredRate:
            c.negotiatedFps_ = c.config_.d("capture.local_fps");
            break;
        case rust::WorkflowOp::DesktopRunInterval:
            interval = std::chrono::nanoseconds(i64(1e9 / c.negotiatedFps_));
            break;
        case rust::WorkflowOp::DesktopRunPacer:
            pacer.emplace();
            break;
        case rust::WorkflowOp::DesktopRunSetNextNow:
            next = std::chrono::steady_clock::now();
            break;
        case rust::WorkflowOp::DesktopRunStopped:
            out[0] = bool(c.stop_);
            break;
        case rust::WorkflowOp::DesktopRunReadRect:
            try {
                rect = target->rect();
            } catch (...) {
                stopCompositionAssist();
                throw;
            }
            if (trackWindow && rect != lastWindowRect) {
                c.desktopRecovery("正在更新游戏窗口采集范围");
                resizeSupported = canResizeDesktopCaptureWindow(c.config_, rect.size());
                lastWindowRect = rect;
            }
            break;
        case rust::WorkflowOp::DesktopRunRectInDesktop:
            out[0] = virtualDesktopRect().contains(rect);
            break;
        case rust::WorkflowOp::DesktopRunSameSize:
            out[0] = rect.size() == initial.size();
            break;
        case rust::WorkflowOp::DesktopRunCanResizeWindow:
            out[0] = resizeSupported;
            break;
        case rust::WorkflowOp::DesktopRunHasDuplication:
            if (trackWindow && duplication && !duplication->bounds.contains(rect))
                duplication.reset();
            out[0] = bool(duplication);
            break;
        case rust::WorkflowOp::DesktopRunCreateDuplication:
            duplication = std::make_unique<Duplication>(trackWindow ? rect : initial);
            missingFrameSince = std::chrono::steady_clock::now();
            cachedBlack = false;
            break;
        case rust::WorkflowOp::DesktopRunClearChanged:
            changed = false;
            break;
        case rust::WorkflowOp::DesktopRunDuplicationFrame:
#ifndef OKWW_WINDOWS7
            if (compositionAssist && !compositionAssist->discardFrame()) stopCompositionAssist();
#endif
            image = duplication->frame(rect, changed);
            if (remoteWindow && changed) {
                cachedBlack = isBlackDesktopFrame(image);
                if (cachedBlack)
                    c.desktopRecovery("DXGI 仅收到黑帧，正在等待远程窗口恢复");
            }
            if (cachedBlack)
                image = {};
            if (image.isNull() && !missingFrameSince)
                missingFrameSince = std::chrono::steady_clock::now();
            break;
        case rust::WorkflowOp::DesktopRunImageNull:
            out[0] = image.isNull();
            break;
        case rust::WorkflowOp::DesktopRunFirstFrameTimedOut:
            out[0] = missingFrameSince &&
                     std::chrono::steady_clock::now() - *missingFrameSince >= std::chrono::milliseconds(1500);
            break;
        case rust::WorkflowOp::DesktopRunUseRemoteFallback:
            ++firstFrameTimeouts;
            out[0] = firstFrameTimeouts >= 2 && c.config_.s("capture.recognition_mode") == "remote";
            break;
        case rust::WorkflowOp::DesktopRunMarkRemoteFallback: {
            stopCompositionAssist();
            std::lock_guard lock(c.mutex_);
            c.usingWin32Fallback_ = true;
            c.negotiatedFps_ = std::min(c.negotiatedFps_, c.config_.d("capture.local_fps"));
            interval = std::chrono::nanoseconds(i64(1e9 / c.negotiatedFps_));
            c.desktopRecovery_ = "DXGI 未收到画面，正在尝试 Win32 采集";
            break;
        }
        case rust::WorkflowOp::DesktopRunReportFirstFrameRetry:
            c.desktopRecovery("DXGI 未收到画面，正在重新建立桌面复制");
            break;
        case rust::WorkflowOp::DesktopRunTryCompositionAssist:
            tryCompositionAssist();
            break;
        case rust::WorkflowOp::DesktopRunImageChanged:
            out[0] = changed;
            break;
        case rust::WorkflowOp::DesktopRunPublishImage:
            c.publish(image.constBits(), size_t(image.sizeInBytes()), image.width(), image.height(),
                      int(image.bytesPerLine()), PixelFormat::BGRA32, false, nowNs());
            break;
        case rust::WorkflowOp::DesktopRunVerifyUnchanged:
            c.verifyUnchangedDesktop(nowNs());
            break;
        case rust::WorkflowOp::DesktopRunWaitMilliseconds:
            pacer->wait(std::chrono::steady_clock::now() + std::chrono::milliseconds(int(a[0])), c.stop_);
            break;
        case rust::WorkflowOp::DesktopRunDropImage:
            image = QImage{};
            break;
        case rust::WorkflowOp::DesktopRunDropRect:
            rect = QRect{};
            break;
        case rust::WorkflowOp::DesktopRunHasGdi:
            out[0] = bool(gdi);
            break;
        case rust::WorkflowOp::DesktopRunCreateGdi:
            gdi = std::make_unique<GdiFrame>();
            break;
        case rust::WorkflowOp::DesktopRunResizeGdi:
            gdi->resize(rect.size());
            break;
        case rust::WorkflowOp::DesktopRunBitBlt:
            out[0] = BitBlt(gdi->dc, 0, 0, rect.width(), rect.height(), gdi->screen, rect.x(), rect.y(),
                            SRCCOPY | CAPTUREBLT) != 0;
            break;
        case rust::WorkflowOp::DesktopRunGdiFlush:
            GdiFlush();
            break;
        case rust::WorkflowOp::DesktopRunPublishGdi:
            if (remoteWindow && isBlackDesktopFrame(QImage(static_cast<const uchar *>(gdi->data),
                                                           rect.width(), rect.height(), rect.width() * 4,
                                                           QImage::Format_RGB32)))
                fail("Win32 仅收到黑帧，正在等待远程窗口恢复");
            c.publish(static_cast<const uint8_t *>(gdi->data), size_t(rect.width()) * rect.height() * 4,
                      rect.width(), rect.height(), rect.width() * 4, PixelFormat::BGRA32, false, nowNs(),
                      true);
            break;
        case rust::WorkflowOp::DesktopRunResetRecovery:
            recoveryBegan = 0;
            firstFrameTimeouts = 0;
            missingFrameSince.reset();
            break;
        case rust::WorkflowOp::DesktopRunClearRecoveryStatus:
            c.desktopRecovery({});
            break;
        case rust::WorkflowOp::DesktopRunHasRecovery:
            out[0] = recoveryBegan != 0;
            break;
        case rust::WorkflowOp::DesktopRunBeginRecovery:
            recoveryBegan = nowNs();
            break;
        case rust::WorkflowOp::DesktopRunRecoveryStatus:
            try {
                std::rethrow_exception(error);
            } catch (const std::exception &e) {
                c.desktopRecovery(errorText(e));
            }
            break;
        case rust::WorkflowOp::DesktopRunResetDuplication:
            duplication.reset();
            break;
        case rust::WorkflowOp::DesktopRunResetGdi:
            gdi.reset();
            break;
        case rust::WorkflowOp::DesktopRunRecoveryExpired:
            out[0] = rust::okww_rs_capture_recovery_expired(nowNs(), recoveryBegan);
            break;
        case rust::WorkflowOp::DesktopRunAdvanceNext:
            next += interval;
            break;
        case rust::WorkflowOp::DesktopRunNextPast:
            out[0] = next < std::chrono::steady_clock::now();
            break;
        case rust::WorkflowOp::DesktopRunWaitNext:
            pacer->wait(next, c.stop_);
            break;
        case rust::WorkflowOp::DesktopRunFailure:
            if (a[0] == 0)
                fail("本机截图尺寸不能超过 8192 像素");
            else if (a[0] == 1)
                fail("截图窗口超出桌面，请将窗口完整移回屏幕内再连接");
            else if (a[0] == 2)
                fail(trackWindow ? "请将采集窗口恢复到至少 1280 × 720 的 16:9 画面"
                                 : "截图窗口尺寸已改变，请重新连接以更新识别与输入坐标");
            else
                fail("Win32 截图失败，请检查窗口是否可见");
            break;
        default:
            fail("Rust 桌面采集流程宿主无效");
        }
    }
};
void Capture::runDesktop() {
    if (config_.originalLocal()) {
        runOriginalWindow();
        return;
    }
    CaptureDesktopRunSdk sdk{*this};
    rust::platformWorkflowRun(rust::WorkflowMethod::DesktopCaptureRun, {}, sdk);
}

} // namespace okww
