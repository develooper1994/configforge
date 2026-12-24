# A program that takes ConfigForge from the wrap, as a consumer would.
project('consumer', 'c', meson_version: '>=0.57.0')

consumer = executable('consumer', 'package_test.c',
  dependencies: dependency('configforge'))
test('consumer', consumer)
