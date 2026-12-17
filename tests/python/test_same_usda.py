# Copyright 2025-2026 João Vítor Silva
# SPDX-License-Identifier: Apache-2.0

"""Golden text comparison (usd_scene_import_test.same_usda): numbers up to
their last digits, and `add` and `append` list ops alike."""

import unittest

import usd_scene_import_test as t


class SameUsdaTest(unittest.TestCase):
    def test_add_and_append_list_ops_compare_equal(self):
        older = 'def "A" (\n    add references = </Flattened_Prototype_1>\n)\n{\n}\n'
        newer = 'def "A" (\n    append references = </Flattened_Prototype_1>\n)\n{\n}\n'
        self.assertTrue(t.same_usda(older, newer))
        self.assertTrue(t.same_usda(newer, older))

    def test_other_list_ops_still_differ(self):
        appended = '    append references = </P>\n'
        self.assertFalse(t.same_usda('    prepend references = </P>\n', appended))
        self.assertFalse(t.same_usda('    delete references = </P>\n', appended))
        self.assertFalse(t.same_usda('    add references = </Q>\n', appended))

    def test_add_inside_a_word_is_kept(self):
        self.assertFalse(t.same_usda('    string address = "x"\n', '    string appendress = "x"\n'))

    def test_last_digits_of_numbers(self):
        self.assertTrue(t.same_usda("double x = 0.7071067811865475\n", "double x = 0.7071067811865476\n"))
        self.assertFalse(t.same_usda("int x = 1\n", "int x = 2\n"))


if __name__ == "__main__":
    unittest.main()
