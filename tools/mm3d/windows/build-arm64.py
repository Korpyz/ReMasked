"""Build and test native Windows ARM64 using the MSVC ARM64 environment."""
import os
from pathlib import Path
import platform
import shutil
import subprocess


def run(*args, env=None):
    subprocess.run(args, check=True, env=env)


if platform.machine().lower() not in ('arm64', 'aarch64'):
    raise RuntimeError('Run this build on a native Windows ARM64 runner')
build = Path('build-windows-arm64')
run('python', '-m', 'unittest', 'discover', '-s', 'tools/mm3d', '-p', 'test_*.py')
run('cmake', '-S', '.', '-B', str(build), '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_C_COMPILER=cl', '-DCMAKE_CXX_COMPILER=cl',
    '-DUSE_SYSTEM_QT=OFF', '-DUSE_SYSTEM_SDL2=OFF', '-DENABLE_LTO=OFF',
    '-DENABLE_MM3D_PRESENTATION=ON', '-DENABLE_MM3D_GAME_FOLDER=ON',
    '-DENABLE_BUILTIN_KEYBLOB=OFF', '-DENABLE_QT=ON', '-DENABLE_VULKAN=ON',
    '-DENABLE_LIBRETRO=OFF', '-DENABLE_ROOM_STANDALONE=OFF',
    '-DENABLE_DISCORD_RPC=OFF', '-DENABLE_QT_UPDATE_CHECKER=OFF')
test_env = os.environ.copy()
qt_bins = [str(p.resolve()) for p in build.glob('externals/qt/*/msvc2022_arm64/bin') if p.is_dir()]
qt_plugins = [str(p.resolve()) for p in build.glob('externals/qt/*/msvc2022_arm64/plugins') if p.is_dir()]
if qt_bins:
    test_env['PATH'] = os.pathsep.join(qt_bins + [test_env.get('PATH', '')])
if qt_plugins:
    test_env['QT_PLUGIN_PATH'] = os.pathsep.join(qt_plugins)
run('cmake', '--build', str(build), '--parallel', '4')
run('ctest', '--test-dir', str(build), '-C', 'Release', '--output-on-failure', env=test_env)
run('cmake', '--build', str(build), '--target', 'bundle', '--parallel', '4')
# Ensure Qt6 ARM64 plugins are present even if cross-hosted windeployqt skips them.
qt_plugin_dirs = [p for p in build.glob('externals/qt/*/msvc2022_arm64/plugins') if p.is_dir()]
if qt_plugin_dirs:
    qt_plugin_root = qt_plugin_dirs[0]
    bundle_plugins = build / 'bundle' / 'plugins'
    for group in ('platforms', 'tls', 'styles', 'imageformats', 'iconengines', 'networkinformation', 'generic', 'multimedia'):
        src_group = qt_plugin_root / group
        if not src_group.is_dir():
            continue
        dst_group = bundle_plugins / group
        for dll in src_group.glob('*.dll'):
            name_lower = dll.name.lower()
            if name_lower == 'ffmpegmediaplugin.dll':
                continue
            if group == 'platforms' and name_lower != 'qwindows.dll':
                continue
            if group == 'multimedia' and name_lower != 'windowsmediaplugin.dll':
                continue
            if (src_group / f'{dll.stem[:-1]}.dll').exists() and dll.stem.endswith('d'):
                continue
            dst_group.mkdir(parents=True, exist_ok=True)
            dst_file = dst_group / dll.name
            if not dst_file.exists():
                shutil.copy2(dll, dst_file)
# Qt's shared libraries use the Microsoft runtime even when the app is static.
redist = Path(os.environ['VCToolsRedistDir']) / 'arm64'
runtime_dirs = list(redist.glob('Microsoft.VC*.CRT'))
if not runtime_dirs:
    raise RuntimeError('Native ARM64 Microsoft C runtime is missing')
for directory in runtime_dirs:
    for dll in directory.glob('*.dll'):
        shutil.copy2(dll, build / 'bundle' / dll.name)
runtime = build / 'python-embed-arm64.zip'
run('python', 'tools/mm3d/windows_python.py', str(runtime), '--architecture', 'arm64')
run('python', 'tools/mm3d/build_desktop_tp_runtime.py')
version = subprocess.check_output(['python', 'tools/mm3d/release_version.py'], text=True).strip()
package = f'artifacts/Majora-ReMasked-{version}-Windows-arm64.zip'
run('python', 'tools/mm3d/package_windows.py', str(build / 'bundle'), package,
    '--python-archive', str(runtime), '--architecture', 'arm64')
run('python', 'tools/mm3d/check_binary_arch.py', package, 'arm64')
run('python', 'tools/mm3d/windows/smoke_setup.py', package)
run('python', 'tools/mm3d/package_source.py',
    f'artifacts/Majora-ReMasked-{version}-Windows-arm64-Source.tar.gz')
