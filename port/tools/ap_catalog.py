"""Writes port/ap_catalog.inc, the names and numbers of the Archipelago world that the in-game client needs, from the world
itself: python port/tools/ap_catalog.py <sly4.apworld or its folder>. Run it again when the world's data.json changes."""
import json
import pathlib
import sys
import zipfile

source = pathlib.Path(sys.argv[1])
if source.is_dir():
    read = lambda name: (source / name).read_text("utf-8")
else:
    archive = zipfile.ZipFile(source)
    read = lambda name: archive.read(f"sly4/{name}").decode("utf-8")
data, version = json.loads(read("data.json")), json.loads(read("archipelago.json"))["world_version"]
assert [u["index"] for u in data["upgrades"]] == list(range(len(data["upgrades"])))
q = lambda s: json.dumps(s, ensure_ascii=True)


def chapter(c):
    jobs = ", ".join(f'{{{q(j["id"])}, {q(j["name"])}, {j["index"]}, {j["stage"]}, {j["part"]}}}' for j in c["jobs"])
    treasures = ", ".join(map(q, c.get("treasures", [])))
    return f'{{{q(c["id"])}, {q(c.get("name", c["id"]))}, {c["episode"]}, {{{jobs}}}, {{{treasures}}}}}'


lines = [f"/* Made by port/tools/ap_catalog.py from the world sly4 {version}: change it there. */",
         f"constexpr char CATALOG_VERSION[] = {q(version)};",
         "const std::vector<ApChapter> CHAPTERS = {"]
lines += [f"    {chapter(c)}," for c in data["chapters"]]
lines += ["};", f"const ApChapter PROLOGUE = {chapter(data['prologue'])};", f"const ApChapter EPILOGUE = {chapter(data['epilogue'])};",
          "const std::vector<ApUpgrade> UPGRADES = {"]
lines += [f'    {{{q(u["name"])}, {q(u["character"])}, {q(u["after_job"])}, {q(u["ability"])}}},' for u in data["upgrades"]]
lines.append("};")
pathlib.Path(__file__).resolve().parent.parent.joinpath("ap_catalog.inc").write_text("\n".join(lines) + "\n", "utf-8", newline="\n")
