"""The common parity gate must reject changed values and diagnostics."""
import unittest
from compare import require, same_observable


class ComparisonTest(unittest.TestCase):
    def setUp(self):
        self.ref = (4, b'partial', ('6','10','125','5','-1',b'limit\n'), 1200, 100, .001)

    def replace(self, i, x):
        c = list(self.ref)
        c[i] = x
        return tuple(c)

    def test_semantics(self):
        for i, val in ((0,0),(1,b'wrong'),(4,101)):
            self.assertFalse(same_observable(self.ref,self.replace(i,val)))
        self.assertFalse(same_observable(self.ref,
                         self.replace(2,('6','10','124','5','-1',b'limit\n'))))

    def test_metrics_are_not_semantics(self):
        self.assertTrue(same_observable(self.ref,self.replace(3,900)))
        self.assertTrue(same_observable(self.ref,self.replace(5,.002)))

    def test_gate_is_active_without_asserts(self):
        with self.assertRaises(RuntimeError):
            require(False, 'must not be optimized out')


if __name__ == '__main__':
    unittest.main()
