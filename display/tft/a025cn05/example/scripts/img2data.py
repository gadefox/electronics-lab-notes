from PIL import Image

WIDTH = 320
HEIGHT = 240
INPUT_IMAGE = "image.jpg"
OUTPUT_HEADER = "image.h"

img = Image.open(INPUT_IMAGE).convert("RGB")
img = img.resize((WIDTH, HEIGHT), Image.Resampling.LANCZOS)

with open(OUTPUT_HEADER, "w") as f:
  f.write("#pragma once\n\n")
  f.write("#include <stdint.h>\n\n")
  f.write(f"#define IMG_WIDTH {WIDTH}\n")
  f.write(f"#define IMG_HEIGHT {HEIGHT}\n\n")
  f.write(f"static const uint32_t image_data[{WIDTH * HEIGHT}] = {{\n")

  pixels = list(img.getdata())
  for i, (r, g, b) in enumerate(pixels):
    rgb = (r << 16) | (g << 8) | b
    if i % 16 == 0:
      f.write("    ")
    f.write(f"0x{rgb:06X}, ")
    if (i + 1) % 16 == 0:
      f.write("\n")

  f.write("\n};\n")
