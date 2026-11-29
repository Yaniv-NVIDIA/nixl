# SPDX-License-Identifier: Apache-2.0
import unittest
from cmx_fault_manifest import select


class RequestSelectionTest(unittest.TestCase):
    def test_rates_count_requests_not_storage_operations(self):
        rows = [{"id": str(i), "attention_keys": [f'{i * 4 + j:032x}' for j in range(4)]}
                for i in range(50)]
        all_requests = dict(select(rows, 1, 7))
        rare = dict(select(rows, 25, 7))
        self.assertEqual(len(all_requests), 50)
        self.assertEqual(set(rare), {"24", "49"})
        self.assertEqual(rare, {rid: all_requests[rid] for rid in rare})

    def test_shared_keys_cannot_claim_a_request_rate(self):
        rows = [{"id": str(i), "attention_keys": ["00" * 16]} for i in range(2)]
        with self.assertRaisesRegex(ValueError, "Shared keys"):
            select(rows, 1, 7)


if __name__ == "__main__":
    unittest.main()
