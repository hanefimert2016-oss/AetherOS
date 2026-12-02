import base64
import hashlib
import pathlib
import sys
import unittest
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
from import_app_submission import extract

class SubmissionTest(unittest.TestCase):
    def test_round_trip_and_tamper(self):
        package=b"FAPP/1\nid=review-demo\nname=Review Demo\nversion=1.0.0\nsummary=Reviewed app\n\necho Hello FalconOS\n"
        body="FALCON-FAPP-REVIEW/1\nsha256="+hashlib.sha256(package).hexdigest()+"\npackage_base64="+base64.b64encode(package).decode()+"\n"
        raw,meta=extract(body)
        self.assertEqual(raw,package)
        self.assertEqual(meta["id"],"review-demo")
        for bad in (body.replace("sha256=","sha256=f",1),body+"extra\n",body.replace("package_base64=","package_base64=!",1),body.replace("FALCON-FAPP-REVIEW/1","Other")):
            with self.assertRaises(ValueError):extract(bad)
        altered=package.replace(b"echo Hello FalconOS",b"echo a; reboot")
        malicious="FALCON-FAPP-REVIEW/1\nsha256="+hashlib.sha256(altered).hexdigest()+"\npackage_base64="+base64.b64encode(altered).decode()+"\n"
        with self.assertRaises(ValueError):extract(malicious)

if __name__=="__main__":unittest.main()
