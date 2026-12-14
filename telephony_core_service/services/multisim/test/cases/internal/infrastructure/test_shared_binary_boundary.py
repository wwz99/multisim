"""Exercise reject and restore paths using synthetic link and loader evidence."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
from check_shared_binary import (
    FACTORY, VERSION, LIBRARY, SOURCE, verify_product_target,
    check_compile_options, check_dependencies, check_export_names, check_imports, check_link_inputs,
    check_consumer_sources,
)


class SharedBinaryBoundaryTest(unittest.TestCase):
    def test_product_declaration_rejects_alternate_dependencies_and_compile_flags(self):
        path = SOURCE / 'infrastructure/assembly/exports/BUILD.gn'
        declaration = path.read_text()
        for addition in ('public_deps = [ "//telephony:tel_core_service" ]',
                         'libs = [ "tel_core_service" ]', 'cflags = [ "-fexceptions" ]',
                         'configs = [ "//test:foreign" ]',
                         'public_external_deps = [ "core_service:tel_core_service" ]',
                         'if (true) { cflags_cc += [ "-fexceptions", "-frtti" ] }',
                         'if (true) { ldflags += [ "-ltel_core_service" ] }'):
            with self.subTest(addition=addition), self.assertRaises(ValueError):
                verify_product_target({'entry.cpp'}, declaration.rstrip().removesuffix('}') + addition + '\n}')
        verify_product_target({'entry.cpp'}, declaration)

    def test_core_service_and_transitive_unknown_dependencies_are_rejected(self):
        approved = {'libc.so.6': '/lib/libc.so.6'}
        with self.assertRaisesRegex(ValueError, 'Unapproved ELF dependencies'):
            check_dependencies(['libtel_core_service.z.so'], approved)
        with self.assertRaisesRegex(ValueError, 'Unapproved ELF dependencies'):
            check_dependencies(['libc.so.6'], approved | {'libtel_core_service.z.so': '/unexpected.so'})
        check_dependencies(['libc.so.6'], approved)

    def test_test_executable_requires_the_shared_dependency(self):
        with self.assertRaisesRegex(ValueError, 'lacks the SIM DT_NEEDED edge'):
            check_dependencies([], {}, consumer=True)
        check_dependencies([LIBRARY], {LIBRARY: '/build/' + LIBRARY}, consumer=True)

    def test_unapproved_business_symbol_is_rejected(self):
        approved = {FACTORY + '@@' + VERSION, VERSION}
        with self.assertRaisesRegex(ValueError, 'unexpected.*SimLeakedOwner'):
            check_export_names(approved | {'SimLeakedOwner'})
        check_export_names(approved)

    def test_executable_cannot_link_target_objects(self):
        production = {'obj/sim_module.o'}
        tests = {'obj/liblibgoogletest.a', 'obj/liblibgooglemock.a'}
        with self.assertRaisesRegex(ValueError, 'embeds production objects'):
            check_link_inputs(production, production, tests | production)
        check_link_inputs(production, production, tests)

    def test_executable_cannot_compile_a_second_copy_of_target_sources(self):
        production = {'card/records/load_session.cpp', 'infrastructure/assembly/sim_module_factory.cpp'}
        with self.assertRaisesRegex(ValueError, 'compiles Target production sources.*load_session'):
            check_consumer_sources({'test/cases/target/shared/flow_test.cpp', 'card/records/load_session.cpp'},
                                   production)
        check_consumer_sources({'test/cases/target/shared/flow_test.cpp'}, production)

    def test_external_reference_requires_a_legal_provider(self):
        provider = {'memcpy@GLIBC_2.14': 'libc.so.6'}
        with self.assertRaisesRegex(ValueError, 'without approved provider'):
            check_imports([('GLOBAL', 'SIMMissingHostImplementation')], provider)
        with self.assertRaisesRegex(ValueError, 'without approved provider'):
            check_imports([('WEAK', 'SIMMissingHostImplementation')], provider)
        self.assertEqual(check_imports([('GLOBAL', 'memcpy@GLIBC_2.14')], provider), provider)

    def test_late_flags_cannot_enable_exceptions_or_rtti(self):
        command = 'clang++ -std=c++17 -fno-exceptions -fno-rtti -fPIC -fvisibility=hidden'
        for flag in ('-fexceptions', '-frtti'):
            with self.subTest(flag=flag), self.assertRaisesRegex(ValueError, 'options conflict'):
                check_compile_options(command + ' ' + flag, 'sim_module.cpp')
        check_compile_options(command, 'sim_module.cpp')
