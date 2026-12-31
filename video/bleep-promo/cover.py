# The cover of a record that does not exist: the test card, cut round.
import sys
from PIL import Image, ImageDraw, ImageFont
out, font = sys.argv[1:3]
N = 2400
im = Image.new("RGB", (N, N), (9, 9, 11)); d = ImageDraw.Draw(im)
bars = [(204, 204, 204), (245, 224, 0), (0, 208, 222), (15, 194, 74), (226, 24, 178), (219, 17, 23), (24, 36, 222)]
disc = Image.new("L", (N, N), 0); ImageDraw.Draw(disc).ellipse((240, 150, N - 240, N - 330), fill=255)
card = Image.new("RGB", (N, N), (9, 9, 11)); c = ImageDraw.Draw(card)
x0, w = 240, (N - 480) / 7
for i, b in enumerate(bars): c.rectangle((x0 + w * i, 0, x0 + w * (i + 1), N), fill=b)
im.paste(card, (0, 0), disc)
f = ImageFont.truetype(font, 330)
t = "1 KHZ"; box = d.textbbox((0, 0), t, font=f)
cy = 150 + (N - 480) / 2
d.rectangle((0, cy - 260, N, cy + 260), fill=(9, 9, 11))
d.text(((N - (box[2] - box[0])) / 2 - box[0], cy - (box[3] - box[1]) / 2 - box[1]), t, font=f, fill=(250, 250, 250))
g = ImageFont.truetype(font, 92); t = "THE TERMINALS"; box = d.textbbox((0, 0), t, font=g)
d.text(((N - (box[2] - box[0])) / 2 - box[0], N - 210), t, font=g, fill=(250, 250, 250))
im.resize((1200, 1200), Image.LANCZOS).save(out, quality=93)
