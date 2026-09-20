# Foam detail

`foam_detail.png` is the unmodified `foam.png` from Wave Harmonic's Crest Ocean System, commit `db0658ff0b2e93e4a9e28cc2867509658b0ecc00`.

Source: https://github.com/wave-harmonic/crest/blob/db0658ff0b2e93e4a9e28cc2867509658b0ecc00/crest/Assets/Crest/Crest/Textures/foam.png

Copyright (c) 2019 Wave Harmonic and contributors. Distributed under the MIT license in `Crest-LICENSE.txt`.

The ocean shader samples the red channel as linear detail data. The FFT simulation still owns foam birth and history. This texture only shapes density within that field, at several physical scales; it is not a replacement for the simulation.
