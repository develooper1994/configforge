# ConfigForge's amalgamation as a Meson project (M-27): WrapDB's
# packagefiles/configforge/meson.build.
project('configforge', 'c',
  version: '2.4.0',
  license: 'Zlib',
  meson_version: '>=0.57.0',
  default_options: ['c_std=c99'])

cc = meson.get_compiler('c')
deps = [dependency('threads')]
if host_machine.system() == 'windows'
  deps += cc.find_library('ws2_32')
elif host_machine.system() == 'darwin'
  deps += dependency('appleframeworks', modules: ['CoreFoundation'])
endif

configforge_lib = static_library('configforge', 'configforge.c',
  dependencies: deps,
  install: true)
install_headers('configforge/configforge.h', subdir: 'configforge')

configforge_dep = declare_dependency(
  link_with: configforge_lib,
  include_directories: include_directories('.'),
  dependencies: deps,
  version: meson.project_version())

import('pkgconfig').generate(configforge_lib,
  description: 'Configuration whose every value can say why it is what it is')
meson.override_dependency('configforge', configforge_dep)
