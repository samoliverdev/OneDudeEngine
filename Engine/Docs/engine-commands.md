# Engine commands

Windows examples below start from the repository root. Build the binaries if needed.

```cmd
cmake -S . -B build
cmake --build build --config Release --target Sandbox onedude
```

## Capture and exit

```cmd
start "" /wait ".\Bin\Sandbox.exe" --scene Sandbox/Scenes/TerrainTest.scene --mode play --capture-viewport "%CD%\terrain.png"
echo %ERRORLEVEL%
```

- `--scene <path>` selects a saved scene. Paths such as `Sandbox/Scenes/PBR.scene` are relative to the project's `Content` folder. The command-line scene workflow defaults to PBR when no scene is specified.
- `--mode edit|play` selects the editor camera or the running game's camera.
- `--capture-viewport <png>` waits for a rendered frame, saves the PNG, and exits. Wait for exit code `0` before opening the image.

## Capture a CPU profile

```cmd
start "" /wait ".\Bin\Sandbox.exe" 10 --capture-profile "%CD%\sample10-cpu.json" --profile-warmup 60 --profile-frames 120
echo %ERRORLEVEL%
```

Sample 10 runs the CPU animator. The capture defaults to 60 warmup frames and
120 recorded frames. Sandbox saves the JSON and exits. Create the output
directory before starting the capture.

Each frame contains the existing CPU profiler events and additional animation
and palette-upload timings. Event offsets and durations are in microseconds.
Detailed scopes include call counts, total time, and maximum call time in
nanoseconds. These totals include nested scopes and can span multiple workers.
Use the animation update and its synchronization event to measure elapsed time.

For animation comparisons, set `OD_ANIMATION_SHARED_FRAMES=0` to sample tracks
individually. Set `OD_ANIMATION_JOB_BATCH=1` to queue one job per animator, or use
a value up to 32 to try different batch sizes. Set these variables before
launching Sandbox and use the same warmup and capture lengths for each run.

## Control a running editor

Start the game in one terminal:

```cmd
.\Bin\Sandbox.exe --live-commands --mode edit
```

Use another terminal:

```cmd
.\Bin\onedude.exe status
.\Bin\onedude.exe list
.\Bin\onedude.exe list --json
.\Bin\onedude.exe command scene open Sandbox/Scenes/PBR.scene
.\Bin\onedude.exe command play
.\Bin\onedude.exe command capture-viewport play.png
.\Bin\onedude.exe command capture-profile cpu-profile.json
.\Bin\onedude.exe command stop
```

Live captures save relative paths from the client terminal. The live CPU
capture records the next 120 complete frames and leaves Sandbox running. Stop
play before opening a different scene. The client discovers a running session
automatically. If several match, use `onedude --pid <pid> status` or put the
same selector before another command. Exit codes are `0` for success, `1` for
a command failure, and `2` for a client or connection error.

## Use live commands in another project

Rebuild your project against the updated engine. If it uses `OD/Entry.h`, the
engine consumes `--live-commands` before the project's argument parser runs.
If it defines its own `main`, call `OD::Application::SetArgs(argc, argv)` first
and read the remaining arguments with `OD::Application::GetArgs()`.

```cmd
MyGame.exe --live-commands
```

From another terminal, run `onedude list` or `onedude list --json` to see what
that process exposes. The Editor module adds `status`, `scene open`, `play`,
`stop`, `capture-viewport`, and `capture-profile`. The Sandbox startup flags `--scene`, `--mode`,
and `--capture-viewport` belong to Sandbox. A project can use live commands
with its own modules and scene system.

## Register a custom command

In an existing module's `OnInit`, register a unique name and a handler.
Add the module through your project's existing module setup so `OnInit` runs.

```cpp
#include "OD/Core/LiveCommands.h"
#include "OD/Core/Log.h"

void MyGameModule::OnInit(){
    const bool registered = OD::LiveCommands::Register(
        *this, "game.echo",
        [](const OD::LiveCommands::Arguments& args, OD::LiveCommands::Reply reply){
            if(args.size() != 1){
                reply(false, "Usage: game.echo <message>");
                return;
            }
            reply(true, args[0]);
        });
    if(!registered) LogError("Could not register game.echo");
}
```

```cmd
onedude command game.echo "hello from my project"
```

The handler receives only the arguments after the command name. Reply with
`true` for exit code `0` or `false` for exit code `1`. Handlers and replies run
on the application thread. For work that spans frames, retain the reply and
invoke it on that thread once the result is ready. The engine removes a
command when its owning module is removed.

To make this discoverable in a separate project, link to this guide from
that project's README or `AGENTS.md` and list the commands its modules add.
