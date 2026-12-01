"""Draws weather.ico (sun behind a cloud)."""
from PIL import Image, ImageDraw

S = 256
img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle((8, 8, S - 8, S - 8), 40, fill=(28, 90, 160, 255))
d.ellipse((120, 30, 220, 130), fill=(255, 205, 60, 255))
cloud = (240, 244, 250, 255)
d.ellipse((50, 100, 130, 180), fill=cloud)
d.ellipse((90, 80, 180, 170), fill=cloud)
d.ellipse((140, 110, 215, 185), fill=cloud)
d.rounded_rectangle((50, 130, 215, 185), 28, fill=cloud)
img.save('weather.ico', sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
