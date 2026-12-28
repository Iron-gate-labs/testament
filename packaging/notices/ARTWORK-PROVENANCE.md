# Artwork provenance

This record covers every raster image compiled into Testament. Basis of each entry:

- **Traced**: the shipped image was compared with the original generated image, which carries the generator's own embedded content credentials (C2PA, OpenAI).
- **Recorded**: the design record made at the time states how the piece was produced.
- **Code**: a program in this source tree draws the piece.

| Set | Files under `themes/` | Origin | Basis |
| --- | --- | --- | --- |
| Ornate Cathedral frame | `cathedral/art/connected/` | Regions of one ChatGPT-generated Cathedral master | Traced: every pixel identical |
| Cathedral icons and scribe | `cathedral/assets/` except `paper-soft.png` | Reduced crops of one ChatGPT-generated interface study | Traced |
| Reading paper | `cathedral/assets/paper-soft.png` | Drawn by `tools/art/make-project-art.py` | Code |
| Illuminated scenes | `illuminated/art/*.jpg` | Crops of four ChatGPT-generated workspace studies | Traced |
| Illuminated textures and frame | `illuminated/art/*.png` | Small procedural textures made for Testament | Recorded |
| Library architecture and panorama | `library/art/architecture.jpg`, `panorama.png`, `rail.png` | Assembled from ChatGPT-generated stained glass, library scenes and leather | Traced |
| Library leather, vellum and book cover | `library/art/leather.jpg`, `vellum.jpg`, `cover.jpg` | Crops of ChatGPT-generated texture and asset sheets | Traced |
| Library icons | `library/art/icons.png` | Adapted from a ChatGPT-generated icon sheet | Traced |
| Library buttons, tabs and frame | `library/art/button-*.png`, `tab-*.png`, `frame.png` | Constructed by program for Testament | Recorded |
| Study Buddy | `modern/buddy/` | Crops of one ChatGPT-generated asset sheet | Traced |
| Modern navigation icons | `modern/modern/icons/` except `nav.mail` | Crops of the same asset sheet | Traced |
| Mail icon | `modern/modern/icons/nav.mail/` | Drawn by `tools/art/make-project-art.py` | Code |
| Living Monastery companions, birds and leaves | `modern/welcome/companions/`, `scenery/` | Sprites extracted from one ChatGPT-generated illustrated sheet | Traced |
| Testament wordmark | `modern/welcome/courtyard-title.png` | Reduced from one ChatGPT-generated wordmark | Traced |
| Devotional panel | `modern/welcome/courtyard-devotional.png` | Constructed by program for Testament | Recorded |
| Living Monastery courtyard | `modern/welcome/welcome_*.png`, `courtyard-foreground.png` | ChatGPT-generated scene made for Testament on 2026-11-30, scaled without smoothing; the foreground is cropped from it | Recorded, and confirmed by Iron Gate Labs on 2026-12-28 |
