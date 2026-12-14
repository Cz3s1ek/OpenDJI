"""USB discovery tests: probe_usb must not depend on lsusb (Windows has none).

Every case injects a fake ``usb``/``usb.core`` module, so no hardware and no
pyusb installation is needed.
"""

import importlib.util
import sys
import os
import types
import unittest


HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "..", "exp_blackbox_rce.py")


def _load_script():
    spec = importlib.util.spec_from_file_location("exp_blackbox_rce_probe", SCRIPT)
    assert spec is not None and spec.loader is not None
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


class _Dev:
    def __init__(self, pid, product="DJI Goggles N3", bus=1, address=7):
        self.idVendor = 0x2CA3
        self.idProduct = pid
        self.bus = bus
        self.address = address
        self._product = product

    @property
    def product(self):
        if self._product is None:
            raise ValueError("no string descriptor")
        return self._product


class ProbeUsbTest(unittest.TestCase):
    def setUp(self):
        self.mod = _load_script()
        self._saved = {k: sys.modules.get(k) for k in ("usb", "usb.core")}

    def tearDown(self):
        for k, v in self._saved.items():
            if v is None:
                sys.modules.pop(k, None)
            else:
                sys.modules[k] = v

    def _install(self, devs=None, error=None):
        usb = types.ModuleType("usb")
        core = types.ModuleType("usb.core")

        def find(**kw):
            if error is not None:
                raise error
            self.assertEqual(kw.get("idVendor"), 0x2CA3,
                             "must filter on the DJI vid")
            self.assertNotIn("idProduct", kw,
                             "the pid changes with the USB mode; never filter on it")
            return devs or []

        setattr(core, "find", find)
        setattr(usb, "core", core)
        sys.modules["usb"] = usb
        sys.modules["usb.core"] = core

    def test_target_present(self):
        self._install([_Dev(0x0020), _Dev(0x1020, "DJI something else")])
        ok, report = self.mod.probe_usb()
        self.assertTrue(ok)
        self.assertIn("2ca3:0020", report)
        self.assertIn("2ca3:1020", report)

    def test_other_pid_is_still_reported_as_the_device(self):
        # our own G3 enumerates as 2ca3:0021 in its current mode
        self._install([_Dev(0x0021, "e3t")])
        ok, report = self.mod.probe_usb()
        self.assertTrue(ok, "a DJI device on the bus is not 'no device'")
        self.assertIn("2ca3:0021", report)

    def test_pinned_pid_is_annotated_but_not_filtered(self):
        self._install([_Dev(0x0021, "e3t")])
        ok, report = self.mod.probe_usb(pid=0x0020)
        self.assertTrue(ok)
        self.assertIn("not 2ca3:0020", report)

    def test_nothing_on_the_bus_points_at_the_driver(self):
        self._install([])
        ok, report = self.mod.probe_usb()
        self.assertFalse(ok)
        self.assertIn("WinUSB", report)
        self.assertIn("Zadig", report)

    def test_backend_error_is_reported_not_swallowed(self):
        self._install(error=RuntimeError("No backend available"))
        ok, report = self.mod.probe_usb()
        self.assertFalse(ok)
        self.assertIn("No backend available", report)

    def test_missing_pyusb_names_the_interpreter(self):
        for k in ("usb", "usb.core"):
            sys.modules[k] = None
        ok, report = self.mod.probe_usb()
        self.assertFalse(ok)
        self.assertIn("pyusb is not installed", report)
        self.assertIn(sys.executable, report)


if __name__ == "__main__":
    unittest.main()
