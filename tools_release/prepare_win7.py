"""Assemble a private, unverified-on-Win7 test installation; never publish it."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import zipfile

from prepare_environment import environment_manifest
from prepare_binary import ENGINE_FOLDERS, ENGINE_FILES, RUNTIME_FOLDERS, COPY_IGNORE
from prepare_binary import windows_path

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = 'win7-sp1-x64'
QT_DIGEST = '75859ae001abfa5ac2aa402ed5716cd9ac89b1010ffd79e8315d578551e5f6e9'
PY_DIGEST = 'df09efedcd8d47c8335e034a7e499b050ea5977091cbcf44fa2a71bb4325e268'
CV_DIGEST = '9c6c1fcea58acdf06edba13148b2246e00c2658143fa51e61ecd370db8c39f63'

def digest(p):
    with Path(p).open('rb') as f: return hashlib.file_digest(f,'sha256').hexdigest()

def ignored(folder, names):
    skipped=set(COPY_IGNORE(folder,names))
    for name in names:
        lower=name.lower()
        if (lower.startswith(('openvino','tbb','qt6web','qtweb','qt6pdf','qtpdf')) or
            lower in {'qdirect2d.dll','qpdf.dll','__pycache__','logs','cache','configs','ok_tasks',
                      '.native-session.lock','.dualpc-session.lock'}):
            skipped.add(name)
        if Path(folder).name == 'PySide6' and lower in {'qml','resources'}:
            skipped.add(name)
        if (Path(folder).name == 'PySide6' and lower.startswith('qt6') and lower.endswith('.dll')
                and not (ROOT/'native/deps/win7/qt6.8.5'/name).is_file()):
            skipped.add(name)
        if lower in {'vccorlib140.dll','d3dcompiler_47.dll'} or lower.startswith('opencv_world4'):
            skipped.add(name)
        if lower.endswith('.exe') and lower not in {'python.exe','pythonw.exe'}:
            skipped.add(name)
        if Path(folder).name == 'site-packages' and (lower.startswith(('pyside6','shiboken6','pip-','pytest-')) or lower in {'pip','pytest','_pytest'}):
            skipped.add(name)
        if Path(folder).name == 'plugins' and lower in {'multimedia','position','sensors','texttospeech','networkinformation'}:
            skipped.add(name)
    return skipped

def copy_tree(a,b):
    shutil.copytree(windows_path(a),windows_path(b),dirs_exist_ok=True,ignore=ignored)

def deliverable(path:Path, stage:Path):
    rel=path.relative_to(stage)
    private={'native-full-data','logs','cache','configs','screenshots','ok_tasks','__pycache__','.pytest_cache','.updates'}
    return (path.is_file() and not any(part in private for part in rel.parts)
            and path.suffix.lower() not in {'.pyc','.pyo'}
            and path.name not in {'PACKAGE.json','ENVIRONMENT.json','.win7-test-stage.json',
                                  '.native-session.lock','.dualpc-session.lock','win7-loader-report.txt'})

def assemble(runtime: Path, build: Path, review: Path):
    release=(ROOT/'native/RELEASE_VERSION').read_text(encoding='utf-8').strip()
    tag='v'+release
    commit=subprocess.check_output(['git','-C',str(ROOT),'rev-parse','HEAD'],text=True).strip()
    tagged=subprocess.check_output(['git','-C',str(ROOT),'rev-parse',tag+'^{commit}'],text=True).strip()
    if commit!=tagged:
        raise RuntimeError('Build Win7 from the published Release commit, not a development checkout')
    version=(build.parent/'generated/release_version.hpp').read_text(encoding='utf-8').split('"')[1]
    if not version.startswith(release+'-win7-test.'):
        raise RuntimeError('Win7 build version does not match its Release baseline')
    models=ROOT/'assets/ocr/ppocrv6-small'
    paired=json.loads((models/'manifest.json').read_text(encoding='utf-8'))
    for name,expected in {'ppocrv6_dict.txt':paired['dictionary_sha256'],
                          'det/det.onnx':paired['assets']['det']['sha256'],
                          'rec/rec.onnx':paired['assets']['rec']['sha256']}.items():
        if digest(models/name)!=expected:
            raise RuntimeError('OCR model/dictionary bytes differ from the pinned files: '+name)
    deps=ROOT/'native/deps/win7'
    assert digest(deps/'cache/qt6_x64_to_run_on_windows7-6.8.5.7z')==QT_DIGEST
    assert digest(deps/'cache/python-3.12.14-embed-amd64.zip')==PY_DIGEST
    assert digest(deps/'cache/opencv-5.0.0-windows.exe')==CV_DIGEST
    stage=review/'OKWW-DualPC-Win7-x64-Test'
    stage.mkdir(parents=True,exist_ok=True)
    marker=stage/'.win7-test-stage.json'
    if any(stage.iterdir()) and not marker.exists():raise RuntimeError('Use a fresh, tool-owned Win7 stage')
    marker.write_text('{"owner":"prepare_win7"}',encoding='utf-8')
    # Earlier interrupted staging may have copied optional QML resources with
    # paths exceeding Win7's limits. Remove only these known generated trees.
    for rel in ('workshop-engine/runtime/Lib/site-packages/PySide6/qml',
                'workshop-engine/runtime/Lib/site-packages/PySide6/resources'):
        target=stage/rel
        if target.exists():
            if stage.resolve() not in target.resolve().parents or target.is_symlink():
                raise RuntimeError('Unsafe staging cleanup path')
            shutil.rmtree(windows_path(target))
    for file in runtime.iterdir():
        if file.is_file() and file.suffix.lower()=='.dll' and file.name not in ignored(str(runtime),[file.name]):
            shutil.copy2(file,stage/file.name)
        elif file.is_dir() and file.name in RUNTIME_FOLDERS:
            copy_tree(file,stage/file.name)
    # Only runtime libraries/plugins; no Qt Designer or other SDK applications.
    qt=deps/'qt6.8.5'
    for file in qt.glob('*.dll'):
        if file.name not in ignored(str(qt),[file.name]):shutil.copy2(file,stage/file.name)
    for folder in ('platforms','styles','imageformats'):
        if (qt/folder).exists():copy_tree(qt/folder,stage/folder)
    shutil.copy2(deps/'opencv5/opencv/build/x64/vc16/bin/opencv_world500.dll',stage/'opencv_world500.dll')
    shutil.copy2(build/'OKWW-DualPC-Win7-x64-Test.exe',stage/'OKWW-DualPC-Native-Dev.exe')
    shutil.copy2(build/'native_runtime_check.exe',stage/'native_runtime_check.exe')
    if (build/'Win7-Loader-Check.exe').exists():shutil.copy2(build/'Win7-Loader-Check.exe',stage/'Win7-Loader-Check.exe')
    for folder in ('assets','icons'):copy_tree(ROOT/folder,stage/folder)
    copy_tree(ROOT/'native/resources',stage/'native/resources')
    engine=stage/'workshop-engine'
    for folder in ENGINE_FOLDERS:copy_tree(ROOT/folder,engine/folder)
    (engine/'dualpc/win7_runtime.json').write_text(
        '{"platform":"win7-sp1-x64","inference":"opencv-dnn"}\n',encoding='utf-8')
    for file in ENGINE_FILES:shutil.copy2(ROOT/file,engine/file)
    copy_tree(ROOT/'workshop/bridge',engine/'workshop/bridge')
    (engine/'ok_tasks').mkdir(exist_ok=True)
    portable=engine/'runtime'
    copy_tree(runtime/'workshop-engine/runtime',portable)
    copy_tree(deps/'python312',portable)
    for file in qt.glob('*.dll'):
        if not file.name.startswith('Qt') and file.name not in ignored(str(qt),[file.name]):shutil.copy2(file,portable/file.name)
    # Embedded Python deliberately ignores PYTHONPATH and the script directory.
    # Resolve all worker imports from this installation, independent of the host.
    (portable/'python312._pth').write_text(
        'python312.zip\n.\nLib\nLib/site-packages\n..\n../workshop/bridge\n../vendor/ok-script\nimport site\n',
        encoding='utf-8')
    # Native bindings keep the same Qt 6.8 ABI but use the Win7 backport DLLs.
    pyside=portable/'Lib/site-packages/PySide6'
    # Bindings must match the backported Qt minor ABI. A current PySide6 wheel
    # cannot be paired with Qt 6.8 just by replacing its Qt DLLs.
    copy_tree(deps/'bindings/PySide6',pyside)
    copy_tree(deps/'bindings/shiboken6',portable/'Lib/site-packages/shiboken6')
    for metadata in (deps/'bindings').glob('*.dist-info'):
        copy_tree(metadata,portable/'Lib/site-packages'/metadata.name)
    for file in qt.glob('*.dll'):
        if file.name not in ignored(str(qt),[file.name]):shutil.copy2(file,pyside/file.name)
    for folder in ('platforms','styles','imageformats'):
        if (qt/folder).exists():copy_tree(qt/folder,pyside/'plugins'/folder)
    for file in ('LICENSE.txt','THIRD-PARTY-DUALPC.md','UPSTREAM.lock.json'):
        shutil.copy2(ROOT/file,stage/file)
    if (runtime/'licenses').exists():copy_tree(runtime/'licenses',stage/'licenses')
    copy_tree(deps/'opencv5/opencv/build/etc/licenses',stage/'licenses/opencv5')
    shutil.copy2(ROOT/'docs/win7-testing.md',stage/'Win7测试步骤.md')
    (stage/'Win7测试说明.txt').write_text(
        'OK-WW双机版 Windows 7 SP1 x64 测试包\n\n'
        '此包尚未在 Win7 实机验收，不代表已正式支持 Win7。请解压到全新目录测试，不覆盖 Win10/11 个人版。\n'
        '用途：Win7 作为脚本控制端；游戏运行在另一台电脑。\n'
        '采集：DirectShow 采集卡（需要厂商 Win7 驱动），或 Win32 远程画面。\n'
        '输入：KMBox Net 或 SendInput。任务、内置角色和 Python 工坊逻辑共用。\n'
        '不提供 DXGI 桌面复制、网页云游戏及现代版本自动更新。\n\n'
        '系统要求：Windows 7 SP1 64位；建议更新 KB2670838（平台更新）、KB3063858（或 KB2533623）、KB2999226（UCRT）。\n'
        '系统补丁由测试者核对和安装，本包不修改系统目录或关闭安全软件。\n'
        '先运行 Win7-Loader-Check.exe，生成 win7-loader-report.txt。再启动 OKWW-DualPC-Native-Dev.exe，检查界面和预览，最后测试实际输入与任务。\n'
        '请反馈系统类型、CPU、采集方式、启动结果、界面截图与日志；错误时复制详情。\n\n'
        'Qt 6.8.5 Win7 回移植：https://github.com/crystalidea/qt6windows7/tree/v6.8.5\n'
        'Python 3.12.14 兼容发行：https://github.com/adang1345/PythonVista/releases/tag/v3.12.14\n'
        'Rust 内核使用 x86_64-win7-windows-msvc 专用标准库；CPU 推理使用 OpenCV DNN。\n'
        '项目：https://github.com/xueyuannnn/okww-dualpc\n反馈：lidada0202@gmail.com\n',encoding='utf-8')
    files=[dict(path=p.relative_to(stage).as_posix(),bytes=p.stat().st_size,sha256=digest(p))
           for p in sorted(stage.rglob('*')) if deliverable(p,stage)]
    manifest=dict(version='0.2.0',release_version=version,variant='full',platform=PLATFORM,
        base_release=dict(tag=tag,commit=commit,url='https://github.com/xueyuannnn/okww-dualpc/releases/tag/'+tag),
        personal_profiles=0,runtime_tested_on_win7=False,distribution='private-test-only',
        exe_sha256=digest(stage/'OKWW-DualPC-Native-Dev.exe'),files=files)
    environment=environment_manifest(manifest,platform=PLATFORM)
    manifest['environment_id']=environment['environment_id']
    (stage/'PACKAGE.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
    (stage/'ENVIRONMENT.json').write_text(json.dumps(environment,indent=2),encoding='utf-8')
    (review/'stage-report.json').write_text(json.dumps(dict(stage=str(stage),version=version,
        environment_id=environment['environment_id'],files=len(files),runtime_tested_on_win7=False),indent=2),encoding='utf-8')
    print(json.dumps(dict(stage=str(stage),files=len(files),environment=environment['environment_id'])),flush=True)
    return stage

def archive(stage:Path,review:Path):
    manifest=json.loads((stage/'PACKAGE.json').read_text(encoding='utf-8'))
    for e in manifest['files']:
        if digest(stage/e['path'])!=e['sha256']:raise RuntimeError('Changed after assembly: '+e['path'])
    path=review/'OK-WW-DualPC-win7-sp1-x64-test.zip'
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=5) as z:
        for e in manifest['files']:z.write(stage/e['path'],stage.name+'/'+e['path'])
        for name in ('PACKAGE.json','ENVIRONMENT.json'):z.write(stage/name,stage.name+'/'+name)
    (review/'SHA256SUMS.txt').write_text(digest(path)+'  '+path.name+'\n',encoding='utf-8')
    print(json.dumps(dict(archive=str(path),bytes=path.stat().st_size,sha256=digest(path))),flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--runtime',type=Path,required=True)
    p.add_argument('--native-build',type=Path,required=True)
    p.add_argument('--review',type=Path,required=True)
    p.add_argument('--archive-only',action='store_true')
    a=p.parse_args();a.review.mkdir(parents=True,exist_ok=True)
    stage=a.review/'OKWW-DualPC-Win7-x64-Test'
    if not a.archive_only:stage=assemble(a.runtime,a.native_build,a.review)
    else:archive(stage,a.review)
