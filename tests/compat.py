"""Feed actual ZIP directory records to the kernel recognizer."""
import io
import pathlib
import subprocess
import sys
import tempfile
import zipfile


def archive(*names, comment=0):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        z.writestr("padding", bytes(8000))
        for name in names:
            z.writestr(name, b"example")
        z.comment = b"x" * comment
    return out.getvalue()


def main(test):
    with tempfile.TemporaryDirectory() as work:
        path = pathlib.Path(work, "test.bin")

        def check(data, expected="zip"):
            path.write_bytes(data)
            subprocess.run([test, expected, path], check=True)

        manifest, dex = "AndroidManifest.xml", "classes.dex"
        plist = "Payload/Demo.app/Info.plist"
        apk = archive(manifest, dex)
        check(apk, "apk")
        check(archive(manifest, "resources.arsc", comment=501), "apk")
        check(archive(plist, comment=65535), "ipa")
        check(archive("Payload/sub/Demo.app/Info.plist"))
        check(archive("Payload/.app/Info.plist"))
        check(archive(manifest, plist, dex))
        check(archive(manifest))
        check(archive("file.apk"))
        check(apk[:-1])
        check(apk.replace(b"classes.dex", b"classes.bin", 1))
        check(apk[:-6] + b"\xff" * 4 + apk[-2:])
        check(apk.replace(b"PK\x01\x02", b"bad!", 1))
        print("Compatibility profile and package tests passed")


if __name__ == "__main__":
    main(sys.argv[1])
