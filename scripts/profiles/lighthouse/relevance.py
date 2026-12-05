"""Is a Lighthouse mention about OUR Lighthouse (Kensington club / settlement / soccer)?  Owner 12/02:
"a lot are generic lighthouse ... like a lighthouse on the water".  Used by load_mentions.py and prune_mentions.py."""
import re

# Newspapers.com rows carry no text, only the paper's place: the Philadelphia region is where "Lighthouse Boys"
# means us; other towns had their own Lighthouse Boys (Corpus Christi, Knoxville, Buffalo …) or real lighthouses.
REGION = re.compile(r",\s*(Pennsylvania|New Jersey|Delaware)$")
PHILLY = re.compile(r"^(Philadelphia|Camden|Chester|Norristown|Bristol|Darby|Media|Upper Darby|Trenton|Wilmington), ")

def newspapers_com_ok(place, year=None):
    """Philadelphia-area papers any year; elsewhere in PA/NJ/DE only once the Boys' Club existed (1897+)."""
    place = place or ''
    if PHILLY.search(place):
        return True
    return bool(REGION.search(place)) and (year is None or int(year) >= 1897)

LH = r"light\s*-?\s*house"
# Unambiguous names of our institutions.
OURS = re.compile(LH + r"\W{0,3}(b[eo]ys'?\W{0,3}(club|c\b)|b\.?\s?c\b|boys'|settlement|girls'?\W{0,3}club|men'?s\W{0,3}club|"
                  r"women'?s\W{0,3}club|day nursery|savings fund|social cent|soccer|f\.?\s?c\b|booters)", re.I)
# Weaker names that count only with a soccer / Philadelphia word close by.
WEAK = re.compile(LH + r"\W{0,3}(boys|club|field|eleven|team|juniors?|football|athletic|cup|girls)", re.I)
CONTEXT = re.compile(r"soccer|football|philadelphia|phila\b|kensington|league|cup\b|goal|match|oppose|kearn|esther|"
                     r"kelly|bradford|lehigh|mascher", re.I)
# Our addresses, allowing for old-OCR spellings (Lehlgh, Maschcr, nvenue).
PLACE = (r"(kensington|le\w{0,3}gh\s*a?\.?\s*\w{0,2}ven\w*|\w{2,3}\s*w(est|\.)?\s*le\w{0,3}gh|west le\w{0,3}gh|masch\w*|erie av|"
         r"esther (w\w* )?kelly|howard (and|&) somerset|front st\w* and le)")
NEAR = re.compile(LH + r".{0,90}" + PLACE + "|" + PLACE + r".{0,90}" + LH, re.I | re.S)
NOT_US = re.compile(r"for the blind|music school|fresnel|\blens\b|keeper|keepin|inspector|engineer|coast guard|"
                    r"lighthouse service|lighthouse board|\blighthouses\b|ontario|new york city|hustler|"
                    r"miles (east|west|north|south)|\b(ships?|vessels?|boats?|breakwater|dressmaker|mason|teamster|contr)\b|"
                    r"lighthouse (point|tender|depot|establishment|district|rock|state park|avenue|lamp|christian)|"
                    r"lighthouse a\.? ?a\b(?![\w.]* ?(club|soccer))", re.I)

def text_ok(text):
    t = re.sub(r"\s+", " ", (text or "").replace("\u2019", "'").replace("\u2018", "'"))
    for m in re.finditer(LH, t, re.I):
        win = t[max(0, m.start() - 120): m.end() + 120]
        if NOT_US.search(win):
            continue
        if OURS.search(win) or NEAR.search(win) or (WEAK.search(win) and CONTEXT.search(win)):
            return True
    return False


def text_verdict(text):
    """mig 5420 — three ways, with the reason, for a page's newsprint read around each hit (check_text.py):
    ('ours', why) · ('left_out', why) · ('unsure', why).  Owner 12/05: cull "based on surronding text"; anything left out
    is listed at the bottom of Lighthouse in the Papers for the owner to go through."""
    t = re.sub(r"\s+", " ", (text or "").replace("’", "'").replace("‘", "'"))
    found = list(re.finditer(LH, t, re.I))
    if not found:
        return 'unsure', 'the text reader couldn’t find the word Lighthouse on the page'
    nots = []
    for m in found:
        win = t[max(0, m.start() - 120): m.end() + 120]
        if NOT_US.search(win):
            nots.append(NOT_US.search(win).group(0))
            continue
        for rx, why in ((OURS, 'names the club'), (NEAR, 'next to our streets'), ):
            k = rx.search(win)
            if k:
                return 'ours', f'{why}: “{k.group(0)[:60]}”'
        if WEAK.search(win) and CONTEXT.search(win):
            return 'ours', f'“{WEAK.search(win).group(0)}” with “{CONTEXT.search(win).group(0)}” nearby'
    if nots:
        return 'left_out', f'a real lighthouse or another one: “{nots[0]}”'
    return 'left_out', 'no club, soccer or Kensington words near “Lighthouse”'
