#!/usr/bin/env python3
"""
scale_images.py - Shared image optimizer for Field_Instrument_Core documentation galleries.

Downscales PNG/JPEG files larger than --threshold-mb to fit within --max-size px
while backing up originals under <dir>/full_res/ (unless --no-backup is passed).
"""

import argparse
import os
import shutil

from PIL import Image

__filename__ = os.path.basename(__file__)
__version__ = "v1.0.0"


def scale_directory(images_dir, max_size, threshold_bytes, keep_backup=True):
    if not os.path.isdir(images_dir):
        print(f"[WARN] Directory not found: {images_dir}")
        return 0

    full_res_dir = os.path.join(images_dir, "full_res")
    if keep_backup and not os.path.exists(full_res_dir):
        os.makedirs(full_res_dir, exist_ok=True)

    count = 0
    for filename in sorted(os.listdir(images_dir)):
        filepath = os.path.join(images_dir, filename)
        if not os.path.isfile(filepath):
            continue
        low = filename.lower()
        if not (low.endswith(".png") or low.endswith(".jpg") or low.endswith(".jpeg")):
            continue

        size_bytes = os.path.getsize(filepath)
        if size_bytes <= threshold_bytes:
            continue

        print(f"Processing {filename} ({size_bytes / 1024 / 1024:.1f} MB)...")
        src_path = filepath
        if keep_backup:
            full_res_path = os.path.join(full_res_dir, filename)
            if not os.path.exists(full_res_path):
                shutil.copy2(filepath, full_res_path)
            src_path = full_res_path

        with Image.open(src_path) as img:
            width, height = img.size
            if width > max_size or height > max_size:
                if width > height:
                    new_width = max_size
                    new_height = int((max_size / width) * height)
                else:
                    new_height = max_size
                    new_width = int((max_size / height) * width)
                print(f"  Scaling from {width}x{height} to {new_width}x{new_height}")
                img = img.resize((new_width, new_height), Image.Resampling.LANCZOS)

            if low.endswith(".png"):
                img.save(filepath, "PNG", optimize=True)
            else:
                img.save(filepath, "JPEG", quality=85, optimize=True)

        count += 1

    return count


def main():
    print(f"=== {__filename__} {__version__} ===")
    parser = argparse.ArgumentParser(description="Scale oversized documentation PNG/JPG images.")
    parser.add_argument("--dir", default="docs/images", help="Target image directory (default: docs/images)")
    parser.add_argument("--max-size", type=int, default=1200, help="Maximum width/height in pixels (default: 1200)")
    parser.add_argument("--threshold-mb", type=float, default=1.5, help="Minimum file size in MB to optimize (default: 1.5)")
    parser.add_argument("--no-backup", action="store_true", help="Do not copy originals into full_res/")
    args = parser.parse_args()

    threshold_bytes = args.threshold_mb * 1024.0 * 1024.0
    count = scale_directory(args.dir, args.max_size, threshold_bytes, keep_backup=(not args.no_backup))
    print(f"Done. Scaled {count} large image(s).")


if __name__ == "__main__":
    main()
