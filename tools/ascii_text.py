"""ascii_text.py IN OUT: a UTF-8 text as plain ASCII for the Amiga (Polish letters
without their marks, other accented letters plain) - MultiView shows it everywhere."""
import sys, unicodedata
MAP = str.maketrans({'ł': 'l', 'Ł': 'L', '–': '-', '—': '-', '„': '"', '”': '"', '’': "'"})
s = open(sys.argv[1], encoding='utf-8').read().translate(MAP)
s = unicodedata.normalize('NFKD', s).encode('ascii', 'ignore').decode('ascii')
open(sys.argv[2], 'w', encoding='ascii', newline='\n').write(s)
