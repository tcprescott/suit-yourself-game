# Preparing shaders

The first time an effect is drawn, its shader has to be compiled and the picture stops for a moment.
The program remembers each shader it has met and prepares them all at the next start, so the pauses
fade as you play. To avoid them from the first start, give it a list made beforehand from your own copy:

```sh
tools/testloop/tour.py origin/main                       # plays every board; takes some hours
SHADER_LIST=~/testloop/shaders.db recomp/setup.sh ...    # or copy the list beside the program as
                                                         # initial_pipeline_cache.db
```

A shader that is not on the list is compiled when it is first needed, as before. The list comes from the
game, so the repository holds none: never commit or share it.

## How it is made

- `patches/wait-for-shaders.patch`: makes `skip_unready_pipelines = false` the default, so an effect
  is never left out of the picture because its shader is still compiling. A `Config.toml` made before
  this patch keeps its old `true`; change it by hand.
- `patches/aurora-shader-waits.patch`: logs how long each frame waited for shaders ("waited 12 ms
  for 1 shaders"). Compiled shaders are saved, so these waits belong to the first time each effect
  is seen. It also lets up to 12 threads (half the processor's) compile shaders, where WiiCompiled
  stops at 4, to keep those waits short.
- `patches/prepare-shaders.patch`, `runtime/src/hle/prepare_shaders.cpp`: compile every shader the
  program already knows about before the game starts, behind a "Preparing graphics" bar.
- `tools/shader_list.py`: merges the shader lists of several runs. See above.
- `tests/first_draw.c`: checks the above with plain colours and no game files. See the top of the file.
