#!/usr/bin/env python3
"""OM-1's page: build.py BASE_WEB FWSC BASEURL OUT  (one WordPress Custom HTML block)"""
import sys, re, base64, hashlib, html
web, fw, url, out = sys.argv[1:5]
strip = lambda s: re.sub(r"^import .*?;\n", "", re.sub(r"^export\s+", "", s, flags=re.M), flags=re.M)
js = "".join(strip(open(f"{web}/{f}", encoding="utf-8").read()) + "\n" for f in ("fm1ports.js", "fm1pkg.js", "fm1ota.js"))
js += open("installer.js", encoding="utf-8").read().replace("{{SHA}}", hashlib.sha256(open(fw, "rb").read()).hexdigest())
open(out + ".js", "w").write(js)
I = [("COZY","Lo-fi-Tasten","DUST, WOW, MUFFLE, SWAY"),("ORBIT","Weltraum-Synths","SWEEP, SPIN, SHIMMER, GRAVITY"),("KOI","Handpan, Kalimba, Marimba","MALLET, RIPPLE, LINGER, SINK"),("HAUNT","Gespenstische Flächen","FOG, DREAD, SHIVER, DEPTH"),("TIDE","Analoge Flächen","GLOW, HALO, DRIFT, SURGE"),("PIP","Chiptune","SHAPE, WOBBLE, ZAP, CRUNCH"),("BONK","Schlagzeug, auf jeder Taste ein anderes","TUNE, DECAY, PUNCH, DIRT"),("URCHIN","FM-Synthese","RATIO, DEPTH, FUZZ, TAIL"),("TWANG","Gezupfte Saiten: Harfe, Gitarre, Sitar, Koto","DAMP, PICK, TONE, BUZZ"),("LAVA","Bässe","FOLD, HEAT, LEAN, SUB"),("KNOT","Glocken","BLOOM, RING, TWIST, WARP"),("INK","Gleitende Solostimme","SLIDE, SHAKE, PRESS, DRY"),("TURBO","Synths der Achtziger","CHORUS, TAPE, GLARE, DRIVE"),("TILT","Elektronische Drumkits im Flipper","TUNE, DECAY, BOUNCE, BITS"),("ORIG","Neun FM-Klänge, vom E-Piano bis zu VOICE 5","BRIGHT, LENGTH, VIBE, CHORUS"),("ACID","Acid-Bass mit rotierender Zitrone","CUTOFF, RESO, ENVMOD, DECAY"),("PLUNK","Gongs, Trommeln und Glocken im Regengarten","TUNE, DECAY, WIND, STORM"),("SONGS","Acht Plätze für ganze Songs","TEMPO, SWING, BARS, CLICK")]
li = "".join(f'<li><span class="om1-pic" role="img" aria-label="Bild von {n}" style="background-image:url({url}om1-instrumente-07.webp);background-position:{(i%6)*20}% {(i//6)*50}%"></span><b>{n}</b>{html.escape(d)}<span class="k">{k}</span></li>' for i,(n,d,k) in enumerate(I))
p = open("page.html", encoding="utf-8").read()
for k, v in {"INST": li, "FW": url+"om1-v0-071-firmware.zip", "SRC": url+"om1-v0-071-quellcode.zip", "VIDEO": url+"om1-v0-071.mp4", "POSTER": url+"om1-start-071.webp"}.items(): p = p.replace("{{%s}}" % k, v)
p = "\n".join(l for l in p.split("\n") if l.strip())
# the script goes in as base64: WordPress rewrites & and < inside scripts. Its readable text is in the source ZIP (web/)
b = base64.b64encode(js.encode()).decode()
p += f'''
<script>
/* OM-1 installer, MPL-2.0, from fm1-base (Charles Vestal, Leo Kuroshita). Readable source: web/ in the source ZIP on this page */
(function(){{var b=atob("{b}");var u=Uint8Array.from(b,function(c){{return c.charCodeAt(0)}});import(URL.createObjectURL(new Blob([u],{{type:"text/javascript"}})));
var o=document.getElementById("om1");function fit(){{o.style.marginLeft="0px";var r=o.getBoundingClientRect();var over=r.right+16-document.documentElement.clientWidth;if(over>0)o.style.marginLeft=-Math.min(over,Math.max(0,r.left-16))+"px"}}fit();addEventListener("resize",fit)}})();
</script>
'''
open(out, "w", encoding="utf-8").write(p)
print(len(p))
