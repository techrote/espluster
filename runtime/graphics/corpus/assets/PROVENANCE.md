# Photographic fixture

`nasa-astronaut.png` is the public-domain NASA astronaut photograph distributed
by scikit-image 0.25.2 as `skimage.data.astronaut()`. The primary upstream
[data documentation](https://scikit-image.org/docs/stable/api/skimage.data.html#skimage.data.astronaut)
identifies NASA as the source and states no known copyright restrictions/public
domain status. The image was loaded with scikit-image and saved losslessly as RGB
PNG with Pillow; its file SHA-256 is
`2418889d0d83962d51facc3832b55cf1849690018a1e873d1c551146555cd02f`.

The laboratory's `tools/add_photography.py` makes 20 independently cropped native
320×240 frames from this 512×512 photograph. Each crop is quantized once to the
canonical RGB565 display reference. That source quantization is disclosed and
must not be confused with a codec preserving the original RGB888 photograph.
No renderer or photographic performance claim is derived from this fixture.
