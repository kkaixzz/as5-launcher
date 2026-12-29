# Third-party code

## GoldHEN Plugin SDK

`src/sandbox.cpp` uses the command numbers, the system call and the saved-state
layout of the [GoldHEN Plugin SDK](https://github.com/GoldHEN/GoldHEN_Plugins_SDK)
(credits there: SiSTRo, ctn123, OSM, jocover, bucanero, OpenOrbis Team, nik).

> MIT License
>
> Copyright (c) 2022 GoldHEN
>
> Permission is hereby granted, free of charge, to any person obtaining a copy
> of this software and associated documentation files (the "Software"), to deal
> in the Software without restriction, including without limitation the rights
> to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
> copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all
> copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
> IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
> FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
> AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
> LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
> OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
> SOFTWARE.

## Studied, not copied

[BetterOrbita](https://github.com/Bib5/BetterOrbita) by Bib5, based on
[Orbita](https://github.com/kiabi-design/Ps5-ui-) by kiabi-design (both GPL-3.0),
showed the order that works on a console: ask GoldHEN first, then list
`/user/app`, read the package's own files from `/mnt/sandbox/pfsmnt/<ID>-app0`,
and go back inside when the program crashes. AS5 does the same steps with its
own code. No file, binary or artwork of theirs is in this repository.
