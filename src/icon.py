"""icon.py: draws takremaster.ico (own drawing, nothing of the game in it): a shield with a tower."""
import os
from PIL import Image, ImageDraw
N = 1024; im = Image.new('RGBA', (N, N)); d = ImageDraw.Draw(im)
def shield(m, fill):
    a, b, top = m, N - m, 90 + m * .6; pts = [(a, top), (N / 2, top - 40), (b, top)]
    pts += [(b - (b - N / 2) * (t / 20) ** 2.6, top + (N - m * 1.25 - top) * (t / 20) ** .8) for t in range(21)]; pts += [(a + (N / 2 - a) * (t / 20) ** 2.6, top + (N - m * 1.25 - top) * (t / 20) ** .8) for t in range(20, -1, -1)]; d.polygon(pts, fill=fill)
shield(60, (62, 38, 10, 255)); shield(80, (226, 172, 58, 255)); shield(124, (92, 58, 16, 255)); shield(138, (128, 26, 32, 255))
g, k = (244, 206, 104, 255), (92, 14, 20, 255)
d.polygon([(372, 420), (652, 420), (690, 770), (334, 770)], fill=g); d.rectangle((336, 330, 688, 430), fill=g)
for x in (336, 453, 570): d.rectangle((x, 250, x + 118 - (0 if x == 570 else 36) - (36 if x == 570 else 0) + 36 * (x == 570) * 0, 340), fill=g)
d.rounded_rectangle((462, 600, 562, 772), 50, fill=k); d.rectangle((462, 700, 562, 772), fill=k); d.rounded_rectangle((490, 470, 534, 550), 20, fill=k)
im.resize((256, 256), Image.LANCZOS).save(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'takremaster.ico'), sizes=[(s, s) for s in (256, 64, 48, 32, 24, 16)])
