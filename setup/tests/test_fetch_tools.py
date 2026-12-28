import hashlib
import io
import os
import sys
import tarfile
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import fetch_tools
from common import NO_NETWORK, Ctx, SetupError

DATA = bytes(range(256)) * 4000


class Handler(BaseHTTPRequestHandler):
    """/ok gives DATA with ranges; /cut drops the line half way the first time; /bad is corrupted."""
    seen = []

    def log_message(self, *a):
        pass

    def do_GET(self):
        ranged = self.headers.get("Range")
        Handler.seen.append((self.path, ranged))
        if self.path == "/gone":
            return self.send_error(404)
        data = DATA[::-1] if self.path == "/bad" else DATA
        start = int(ranged[6:-1]) if ranged else 0
        if start >= len(data):
            return self.send_error(416)
        self.send_response(206 if ranged else 200)
        self.send_header("Content-Length", str(len(data) - start))
        self.end_headers()
        body = data[start:]
        if self.path == "/cut" and not ranged:
            body = body[:len(body) // 2]
        self.wfile.write(body)


class Download(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="fetch t é ")
        self.addCleanup(self.tmp.cleanup)
        self.ctx = Ctx(self.tmp.name)
        self.dl = os.path.join(self.tmp.name, "dl")
        Handler.seen = []
        wait = mock.patch.object(fetch_tools, "WAIT", 0)
        wait.start()
        self.addCleanup(wait.stop)

    def item(self, path, size=len(DATA), port=None):
        return dict(name="Thing", file="thing.bin", size=size, sha=hashlib.sha256(DATA).hexdigest(),
                    url=f"http://127.0.0.1:{port or self.server.server_port}{path}")

    def read(self, path):
        with open(path, "rb") as f:
            return f.read()

    def test_good_then_skipped(self):
        path = fetch_tools.download(self.ctx, self.item("/ok"), self.dl)
        self.assertEqual(self.read(path), DATA)
        fetch_tools.download(self.ctx, self.item("/ok"), self.dl)
        self.assertEqual(len(Handler.seen), 1)

    def test_cut_download_resumes_with_range(self):
        path = fetch_tools.download(self.ctx, self.item("/cut"), self.dl)
        self.assertEqual(self.read(path), DATA)
        self.assertEqual(Handler.seen[1], ("/cut", f"bytes={len(DATA) // 2}-"))

    def test_partial_file_from_last_time_is_used(self):
        os.makedirs(self.dl)
        with open(os.path.join(self.dl, "thing.bin.part"), "wb") as f:
            f.write(DATA[:1000])
        fetch_tools.download(self.ctx, self.item("/ok"), self.dl)
        self.assertEqual(Handler.seen, [("/ok", "bytes=1000-")])

    def test_complete_partial_file(self):
        os.makedirs(self.dl)
        with open(os.path.join(self.dl, "thing.bin.part"), "wb") as f:
            f.write(DATA)
        self.assertEqual(self.read(fetch_tools.download(self.ctx, self.item("/ok"), self.dl)), DATA)

    def test_size_in_the_list_may_be_wrong(self):
        path = fetch_tools.download(self.ctx, self.item("/ok", size=len(DATA) + 500), self.dl)
        self.assertEqual(self.read(path), DATA)

    def test_corrupted_is_refused(self):
        with self.assertRaises(SetupError) as e:
            fetch_tools.download(self.ctx, self.item("/bad"), self.dl)
        self.assertIn("refused", e.exception.message)
        self.assertEqual(os.listdir(self.dl), [])

    def test_gone(self):
        with self.assertRaises(SetupError):
            fetch_tools.download(self.ctx, self.item("/gone"), self.dl)
        self.assertEqual(len(Handler.seen), 1)

    def test_no_network(self):
        with self.assertRaises(SetupError) as e:
            fetch_tools.download(self.ctx, self.item("/ok", port=9), self.dl)
        self.assertEqual(e.exception.code, NO_NETWORK)


class Steps(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.ctx = Ctx(self.tmp.name)

    def test_licence_is_asked_before_anything_is_fetched(self):
        with mock.patch.object(fetch_tools, "download", side_effect=AssertionError):
            with self.assertRaises(SetupError) as e:
                fetch_tools.run(self.ctx, False)
        self.assertIn("licence", e.exception.message)

    def test_folders_windows_installer_cannot_use(self):
        self.assertFalse(fetch_tools._odd_path(self.tmp.name))
        self.assertTrue(fetch_tools._odd_path(os.path.join(self.tmp.name, "a [1]")))
        self.assertTrue(fetch_tools._odd_path(os.path.join(self.tmp.name, "\U0001F3AE")))

    def test_tar_takes_only_wanted_files_and_copies_links(self):
        arc = os.path.join(self.tmp.name, "a.tar.xz")
        with tarfile.open(arc, "w:xz") as t:
            def add(name, data=None, link=None):
                info = tarfile.TarInfo("top/" + name)
                if link:
                    info.type, info.linkname = tarfile.SYMTYPE, link
                else:
                    info.size = len(data)
                t.addfile(info, None if link else io.BytesIO(data))

            add("bin/clang.exe", b"compiler")
            add("bin/other.exe", b"no")
            add("bin/clang-cl.exe", link="clang.exe")
        out = os.path.join(self.tmp.name, "out")
        fetch_tools._untar(self.ctx, arc, out, fetch_tools._llvm_wanted, fetch_tools.Meter(self.ctx, 1))
        with open(os.path.join(out, "bin", "clang-cl.exe"), "rb") as f:
            self.assertEqual(f.read(), b"compiler")
        self.assertFalse(os.path.exists(os.path.join(out, "bin", "other.exe")))


if __name__ == "__main__":
    unittest.main()
