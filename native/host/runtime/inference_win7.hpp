#pragma once
#include "common.hpp"
#include <opencv2/dnn.hpp>
#include <future>
#include <numeric>
#include <limits>
#include <algorithm>
#include <cstring>
#include <type_traits>

namespace okww::legacy_inference {
using Shape = std::vector<size_t>;
namespace element { inline constexpr int f32 = 1; }
struct inference_num_threads { int count; explicit inference_num_threads(int n) : count(n) {} };

namespace detail {
// Read just the ONNX input dimensions. Do not infer a model's input shape from
// its filename or hard-code the echo model size.
struct Wire {
    const unsigned char *p = nullptr, *end = nullptr;
    uint64_t varint() {
        uint64_t value = 0;
        for (unsigned shift = 0; shift < 64; shift += 7) {
            if (p == end) fail("ONNX 元数据不完整");
            const auto byte = *p++;
            if (shift == 63 && byte > 1) fail("ONNX 元数据整数溢出");
            value |= uint64_t(byte & 127) << shift;
            if (!(byte & 128)) return value;
        }
        fail("ONNX 元数据整数无效");
    }
    Wire bytes() {
        const auto n = varint();
        if (n > uint64_t(end - p)) fail("ONNX 元数据范围无效");
        const auto first = p; p += size_t(n); return {first, p};
    }
    void skip(unsigned type) {
        switch (type) {
        case 0: varint(); return;
        case 1: if (end-p >= 8) {p+=8; return;} break;
        case 2: bytes(); return;
        case 5: if (end-p >= 4) {p+=4; return;} break;
        }
        fail("ONNX 元数据字段无效");
    }
    Wire message(unsigned number) const {
        auto scan = *this;
        while (scan.p != scan.end) {
            const auto tag = scan.varint();
            if ((tag >> 3) == number && (tag & 7) == 2) return scan.bytes();
            scan.skip(unsigned(tag & 7));
        }
        fail("ONNX 模型缺少输入形状");
    }
};
inline Shape inputShape(const QByteArray &model) {
    auto start = reinterpret_cast<const unsigned char *>(model.constData());
    const Wire root{start, start + model.size()};
    // Model.graph -> Graph.input -> ValueInfo.type -> tensor_type -> shape.
    auto shape = root.message(7).message(11).message(2).message(1).message(2);
    Shape dims;
    while (shape.p != shape.end) {
        const auto tag = shape.varint();
        if ((tag >> 3) != 1 || (tag & 7) != 2) {shape.skip(unsigned(tag & 7)); continue;}
        auto dim = shape.bytes();
        size_t value = 0;
        while (dim.p != dim.end) {
            const auto dt = dim.varint();
            if ((dt >> 3) == 1 && (dt & 7) == 0) {
                const auto n = dim.varint();
                if (n > uint64_t(std::numeric_limits<int>::max())) fail("ONNX 输入维度过大");
                value = size_t(n);
            } else dim.skip(unsigned(dt & 7));
        }
        dims.push_back(value);
    }
    if (dims.empty()) fail("ONNX 输入形状为空");
    return dims;
}
}

class Tensor {
    Shape shape_;
    std::shared_ptr<std::vector<float>> values_;
public:
    Tensor() = default;
    Tensor(int type, Shape shape) : shape_(std::move(shape)) {
        if (type != element::f32) fail("Win7 推理只接受 float32 输入");
        size_t count = 1;
        for (auto n : shape_) {
            if (!n || n > std::numeric_limits<size_t>::max() / count / sizeof(float))
                fail("Win7 推理张量尺寸无效");
            count *= n;
        }
        values_ = std::make_shared<std::vector<float>>(count);
    }
    Shape get_shape() const {return shape_;}
    size_t get_size() const {return values_ ? values_->size() : 0;}
    size_t get_byte_size() const {return get_size() * sizeof(float);}
    int get_element_type() const {return element::f32;}
    template<class T=float> T *data() {
        static_assert(std::is_same_v<std::remove_const_t<T>,float>); return values_ ? values_->data() : nullptr;
    }
    template<class T=float> const T *data() const {
        static_assert(std::is_same_v<std::remove_const_t<T>,float>); return values_ ? values_->data() : nullptr;
    }
};

struct ModelState {
    cv::dnn::Net net;
    Shape input;
    std::mutex mutex;
};
class InferRequest;
class CompiledModel {
    std::shared_ptr<ModelState> state_;
    friend class InferRequest;
public:
    struct Input {
        Shape dims;
        Shape get_shape() const {
            if (std::find(dims.begin(),dims.end(),0) != dims.end()) fail("模型输入形状是动态的");
            return dims;
        }
    };
    CompiledModel() = default;
    explicit operator bool() const noexcept {return bool(state_);}
    explicit CompiledModel(std::shared_ptr<ModelState> s) : state_(std::move(s)) {}
    Input input() const {if (!state_) fail("推理模型尚未载入"); return {state_->input};}
    InferRequest create_infer_request() const;
};

class InferRequest {
    struct State {
        std::shared_ptr<ModelState> model;
        Tensor input, output;
        std::future<void> work;
        void execute() {
            const auto dims = input.get_shape();
            std::vector<int> sizes(dims.begin(),dims.end());
            cv::Mat value(int(sizes.size()), sizes.data(), CV_32F, input.data<float>());
            std::lock_guard lock(model->mutex);
            model->net.setInput(value);
            auto result = model->net.forward();
            if (result.type() != CV_32F || !result.isContinuous()) fail("Win7 推理输出格式无效");
            Shape shape;
            for (int i=0;i<result.dims;++i) shape.push_back(size_t(result.size[i]));
            output = Tensor(element::f32, std::move(shape));
            std::memcpy(output.data<float>(),result.ptr<float>(),output.get_byte_size());
        }
    };
    std::shared_ptr<State> state_;
public:
    InferRequest() = default;
    explicit InferRequest(std::shared_ptr<ModelState> model) : state_(std::make_shared<State>()) {state_->model=std::move(model);}
    void wait() {if (state_ && state_->work.valid()) state_->work.get();}
    void set_input_tensor(Tensor value) {wait();state_->input=std::move(value);}
    void infer() {wait();state_->execute();}
    void start_async() {
        wait();
        // work is the last State member: its destructor drains the worker
        // before input, output and model are destroyed. Do not capture a
        // shared_ptr here, which would create a State/future ownership cycle.
        auto state=state_.get();
        state_->work=std::async(std::launch::async,[state]{state->execute();});
    }
    bool wait_for(std::chrono::milliseconds interval) {
        return !state_->work.valid() || state_->work.wait_for(interval)==std::future_status::ready;
    }
    void cancel() {
        // OpenCV DNN has no preemptive CPU cancellation. Keep ownership and
        // drain the call; device input is released by the task lifecycle.
    }
    Tensor get_output_tensor() {wait();return state_->output;}
    CompiledModel get_compiled_model() const {return CompiledModel(state_->model);}
};
inline InferRequest CompiledModel::create_infer_request() const {
    if (!state_) fail("推理模型尚未载入"); return InferRequest(state_);
}
class Core {
public:
    CompiledModel compile_model(const std::string &path,const char *,inference_num_threads threads) {
        QFile file(QString::fromUtf8(path.data(),qsizetype(path.size())));
        if (!file.open(QIODevice::ReadOnly)) fail("推理模型无法读取："+file.fileName());
        const auto bytes=file.readAll();
        auto state=std::make_shared<ModelState>();
        state->input=detail::inputShape(bytes);
        state->net=cv::dnn::readNetFromONNX(reinterpret_cast<const char *>(bytes.constData()),size_t(bytes.size()));
        state->net.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
        // The OpenCV 5 graph engine executes on CPU and does not implement
        // the legacy setPreferableTarget() selector.
        cv::setNumThreads(std::max(1,threads.count));
        return CompiledModel(std::move(state));
    }
};
} // namespace okww::legacy_inference
