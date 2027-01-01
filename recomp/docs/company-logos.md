# Company logos

The Square Enix and Marvelous AQL logos at startup take three seconds together instead of eight, and any button skips
what is left of them. In the original, a button only ended the logo on screen.

`tools/testloop/logos.py FOLDER` measures them; `FOLDER` is what `tools/testloop/build.sh` printed.

## How it is made

- `runtime/src/hle/fs_company_logos.cpp`: how long the logos stay, and skipping them.
