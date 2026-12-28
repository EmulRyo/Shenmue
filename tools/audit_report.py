# Sorts by severity what the audit of the cutscenes found (tests/auditCutscenes.c), as a Markdown list:
#   python tools/audit_report.py <report.md> <audit.tsv>...
# tools/audit_verdicts.tsv has what is already known of some findings, after looking at them: "fault" (seen), "doubt" (seen,
# but it may be so in the game) or "ok" (left out). Its fields are those of the audit that identify a finding; "*" is any
import collections
import os
import sys

FAULT, LIKELY, POSSIBLE, LOW, UNSEEN = range(5)     # UNSEEN: out of the view of the camera, only counted
TITLES = ["Faults seen on the screen", "Likely faults", "Possible faults", "Low: authored in the file, or not played"]

# Ignored functions that change the picture, and the ones known to change nothing that is seen
VISUAL = {
    "062": "LightsReset", "065": "LightEnable", "068": "DirectionalLight", "069": "PointLight",
    "10B": "CharacterLightColor", "15B": "CharacterOwnLightColor", "16B": "CharacterOwnLight",
    "02C": "LookAtStart", "16C": "LookAt", "15F": "CameraFade",
}
HARMLESS = {
    "000", "00E", "026", "02D", "031", "032", "046", "04F", "051", "05D", "071", "074", "0CA", "116", "143", "184", "193",
    "195", "1AF",
}
SOUNDS = ("voice", "effect", "sound", "music", "stream", "lipsync")


def read_table(path):
    with open(path, encoding="utf8", errors="replace") as file:
        return [line.rstrip("\r\n").split("\t") for line in file if line.strip()]


def verdict_of(row, verdicts):
    key = (row[0], row[2], row[3], row[4], row[6], row[5])
    for verdict in verdicts:
        if all(want in ("*", have) for want, have in zip(verdict[:6], key)):
            return verdict[6], verdict[7]
    return None, ""


# Meters that the curves of the file move the character at the jump, or 0
def curves_move(detail):
    words = detail.split()
    return float(words[words.index("curves") + 1]) if "curves" in words else 0.0


def severity(row):
    kind, value, visible, cut, detail = row[4], float(row[7]), int(row[8]), int(row[9]), row[10]
    if kind in ("open", "motion", "texture"):
        return LIKELY
    if kind in ("model", "placed"):
        if value == 0:
            return UNSEEN
        return LIKELY if kind == "model" else POSSIBLE
    if kind in SOUNDS:
        return POSSIBLE if "carried" in detail else LIKELY
    if kind == "sync":
        # What the program changes is drawn in the last frame of the shot, before the cut
        return LIKELY if cut == -1 and detail in ("attached", "displayed") else None
    if kind == "camera":
        return POSSIBLE
    if kind in ("body", "joint", "spike"):
        if visible == 0:
            return UNSEEN
        if curves_move(detail) > value / 2:
            return LOW
        return LIKELY if visible == 2 else POSSIBLE
    if kind == "program":
        return LOW
    return None


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    verdicts = read_table(os.path.join(here, "audit_verdicts.tsv"))[1:]
    rows = [row for path in sys.argv[2:] for row in read_table(path)]
    sys.stdout = open(sys.argv[1], "w", encoding="utf8")
    cutscene = lambda row: "%s/%s %s %s" % (row[0], row[1], row[2], row[3])
    groups = [collections.OrderedDict() for _ in TITLES]
    looked = unseen = 0
    for row in rows:
        level = severity(row)
        if level is None:
            continue
        verdict, note = verdict_of(row, verdicts)
        if verdict == "ok":
            looked += 1
            continue
        if verdict == "fault":
            level = FAULT
        elif verdict == "doubt":
            level = POSSIBLE
        if level == UNSEEN:
            unseen += 1
            continue
        # A line per cutscene and kind (and detail of the program), with what it has and where
        key = (cutscene(row).strip(), row[4], note or (row[10] if row[4] == "program" else ""))
        groups[level].setdefault(key, []).append(row)

    print("# Audit of the cutscenes\n")
    print("%d cutscenes read to the end; %d findings left out after looking at them, and %d out of the view of the camera.\n" %
          (sum(row[4] == "end" for row in rows), looked, unseen))
    for title, group in zip(TITLES, groups):
        print("## %s (%d)\n" % (title, len(group)))
        order = lambda item: (item[0][1], -max(float(row[7]) for row in item[1]))
        for (name, kind, note), found in sorted(group.items(), key=order):
            places = []
            for row in found:
                place = "%s f%s" % (row[6], row[5])
                if kind in ("body", "joint", "spike"):
                    place += " (%.2f m)" % float(row[7])
                if place not in places:
                    places.append(place)
            more = ", and %d more" % (len(places) - 8) if len(places) > 8 else ""
            print("- **%s** %s: %s%s%s" % (name, kind, ", ".join(places[:8]), more, ". " + note if note else ""))
        print()

    calls = collections.defaultdict(lambda: [set(), set(), 0])
    for row in rows:
        if row[4] == "call" and " ignored," in row[10]:
            entry = calls[row[6]]
            entry[0].add(cutscene(row))
            if int(row[5]) > 0:
                entry[1].add(cutscene(row))
            entry[2] += int(float(row[7]))
    print("## Functions of the game that are ignored\n")
    print("| ID | Name | Kind | Cutscenes | After the first frame | Calls |\n|---|---|---|---|---|---|")
    names = {row[6]: row[10].split(" ")[0] for row in rows if row[4] == "call"}
    kinds = ["changes the picture", "unknown", "nothing to see"]
    kind_of = lambda name: 0 if name in VISUAL else 2 if name in HARMLESS else 1
    for name, entry in sorted(calls.items(), key=lambda item: (kind_of(item[0]), -len(item[1][0]))):
        print("| %s | %s | %s | %d | %d | %d |" %
              (name, names[name], kinds[kind_of(name)], len(entry[0]), len(entry[1]), entry[2]))


main()
