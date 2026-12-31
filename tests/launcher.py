"""Check the real launcher without requiring a boot image or running QEMU."""
import os
from pathlib import Path
import subprocess
import tempfile

RULES = r"""
include mk/qemu.mk
QEMU_CMD = printf '%s\n' vm
run-bios-64 run-efi run-arm64 run-efi-aa64 run-riscv64:
	$(start_vm)
"""


def launch(target, root, data="", debug=0, success=True):
    env = os.environ.copy()
    for name in ("MAKEFLAGS", "MAKEOVERRIDES", "MFLAGS", "GNUMAKEFLAGS"):
        env.pop(name, None)
    result = subprocess.run(
        ["make", "--no-print-directory", "-s", "-f", "-", target, f"DEBUG={debug}",
         f"ROOT_IMAGE={root}", f"DATA_IMAGE={data}"],
        input=RULES, env=env, text=True, capture_output=True)
    assert (result.returncode == 0) == success, result.stderr
    return result.stdout.splitlines()


def check():
    with tempfile.TemporaryDirectory() as work:
        root = Path(work) / "root.img"
        data = Path(work) / "guest's files.img"
        launch("run-bios-64", root, data, success=False)
        assert not root.exists()
        data.write_bytes(b"untouched")
        targets = ["run-bios-64", "run-efi", "run-arm64", "run-efi-aa64", "run-riscv64"]
        for target in targets:
            args = launch(target, root, data)
            assert args.count("-drive") == 2
            assert f"if=none,id=system,file={root},format=raw" in args
            assert f"if=none,id=data,file={data},format=raw,readonly=on" in args
            pci = target in targets[:2]
            device = "virtio-blk-pci,disable-legacy=on" if pci else "virtio-blk-device"
            assert all(f"{device},drive={name}" in args for name in ("system", "data"))
            assert launch(target, root, data, debug=1) == ["vm"]
        assert launch("run-bios-64", root).count("-drive") == 1
        launch("run-arm64", root, root, success=False)
        launch("run-arm64", "bad,name", data, success=False)
        root.write_bytes(b"invalid")
        assert launch("run-bios-64", root, data) == ["vm"]
        assert root.read_bytes() == b"invalid" and data.read_bytes() == b"untouched"
    print("Root and read-only secondary disk launcher checks passed")


if __name__ == "__main__":
    check()
