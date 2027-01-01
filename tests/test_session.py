import unittest

from tools.check_session import compare, template


def fixture(role):
    sheet = template(role)
    sheet.update(run=role, route="fixture")
    for i, segment in enumerate(sheet["segments"]):
        segment.update(start_s=i * 300, end_s=(i + 1) * 300)
        segment["checks"] = dict.fromkeys(segment["checks"], True)
        segment["defects"] = dict.fromkeys(segment["defects"], False)
    return sheet


class SessionTests(unittest.TestCase):
    def setUp(self):
        self.reference = fixture("reference")
        self.candidate = fixture("candidate")

    def test_duration(self):
        final = self.candidate["segments"][-1]
        # The first twelve segments must leave room for a positive final interval.
        self.candidate["segments"][-2]["end_s"] = final["start_s"] = 3500
        final["end_s"] = 3600
        self.assertEqual(compare(self.reference, self.candidate)["status"], "reviewed")
        final["end_s"] -= 1
        self.assertEqual(compare(self.reference, self.candidate)["status"], "blocked")

    def test_defects_and_failed_comparisons(self):
        self.reference["segments"][0]["checks"]["water"] = False
        self.candidate["segments"][2]["defects"]["major_visual_defect"] = True
        self.candidate["segments"][-1]["checks"]["restored_progress"] = False
        result = compare(self.reference, self.candidate)
        self.assertEqual(result["status"], "blocked")
        self.assertEqual([i["issue"] for i in result["issues"]],
                         ["water", "major_visual_defect", "restored_progress"])

    def test_missing_or_inconsistent(self):
        for key, value in (("revision", "1.4.2"), ("role", "reference"), ("route", "different"),
                           ("run", "reference"), ("schema", True), ("segments", [])):
            with self.subTest(key=key), self.assertRaises(ValueError):
                compare(self.reference, dict(self.candidate, **{key: value}))
        for key, value in (("start_s", 299), ("start_s", 301), ("end_s", 300),
                           ("checks", {}), ("defects", {}), ("scene", "other")):
            candidate = fixture("candidate")
            candidate["segments"][1][key] = value
            with self.subTest(key=key), self.assertRaises(ValueError):
                compare(self.reference, candidate)
        for unreviewed in (None, 1, "true"):
            self.candidate["segments"][0]["checks"]["water"] = unreviewed
            with self.assertRaises(ValueError):
                compare(self.reference, self.candidate)
