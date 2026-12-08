project('papers', ['c', 'cpp'], version: '0.1.0', meson_version: '>=1.1',
  default_options: ['cpp_std=c++23', 'warning_level=2'])
add_project_arguments('-Wno-missing-field-initializers', language: 'cpp')
add_project_arguments('-DPAPERS_INSTALL_ASSETS="' + (get_option('prefix') / get_option('datadir') / 'papers/assets') + '"', language: 'cpp')

subdir('vendor/noctalia-ui')
scanner = find_program('wayland-scanner')
layer_xml = files('data/wlr-layer-shell-unstable-v1.xml')
layer_h = custom_target('layer-shell-header', input: layer_xml,
  output: 'wlr-layer-shell-client-protocol.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
layer_c = custom_target('layer-shell-code', input: layer_xml,
  output: 'wlr-layer-shell-protocol.c', depends: layer_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

common_deps = [dependency('nlohmann_json'), dependency('threads'), dependency('libcurl')]
common = static_library('papers-common', 'src/model.cpp', 'src/ipc.cpp', 'src/process.cpp', 'src/theme.cpp', 'src/layer_config.cpp', 'src/appearance.cpp', 'src/online.cpp',
  dependencies: common_deps, include_directories: include_directories('src'))
common_dep = declare_dependency(link_with: common, dependencies: common_deps,
  include_directories: include_directories('src'))
native = static_library('papers-native', 'src/runtime.cpp', 'src/decoder.cpp',
  dependencies: [noctalia_ui_dep, dependency('libwebp')])
native_dep = declare_dependency(link_with: native,
  dependencies: [noctalia_ui_dep, dependency('libwebp'), common_dep])

executable('papers', ['src/picker.cpp', 'src/slices.cpp', 'src/slice_node.cpp', 'src/background.cpp', layer_h, layer_c], dependencies: native_dep, install: true)
executable('papersd', ['src/daemon.cpp', 'src/background.cpp', 'src/video.cpp', layer_h, layer_c],
  dependencies: native_dep, install: true)
executable('papersctl', 'src/control.cpp', dependencies: common_dep, install: true)
executable('papers-helper', 'src/helper.cpp', install: true)
test('model-and-ipc', executable('model-test', 'tests/model_test.cpp', dependencies: common_dep))
test('raster-decoder', executable('decoder-test', 'tests/decoder_test.cpp', dependencies: native_dep))
test('helpers-palettes-providers', executable('core-test', 'tests/core_test.cpp', dependencies: common_dep))
test('appearance', executable('appearance-test', 'tests/appearance_test.cpp', dependencies: common_dep))
test('layer-configuration', executable('layer-config-test', 'tests/layer_config_test.cpp', dependencies: common_dep))
pointer_xml = files('tests/wlr-virtual-pointer-unstable-v1.xml')
pointer_h = custom_target('virtual-pointer-header', input: pointer_xml, output: 'virtual-pointer-client.h',
  command: [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
pointer_c = custom_target('virtual-pointer-code', input: pointer_xml, output: 'virtual-pointer-code.c', depends: pointer_h,
  command: [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
executable('pointer-test-driver', ['tests/pointer_driver.cpp', pointer_h, pointer_c], dependencies: dependency('wayland-client'))
install_data('data/papers.desktop', install_dir: get_option('datadir') / 'applications')
install_data('data/papers.svg', install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')
install_subdir('vendor/noctalia-ui/assets', install_dir: get_option('datadir') / 'papers')
install_data('README.md', 'THIRD_PARTY.md', install_dir: get_option('datadir') / 'doc/papers')
install_data('LICENSE', 'data/wlr-layer-shell-LICENSE', 'data/notaker-LICENSE', install_dir: get_option('datadir') / 'licenses/papers')
install_data('vendor/noctalia-ui/LICENSE', rename: 'noctalia-ui-LICENSE', install_dir: get_option('datadir') / 'licenses/papers')
