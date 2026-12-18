# build.ps1 [arguments] - builds FruitSurf in Docker (clang + the PS5 payload SDK v0.50).
#   .\build.ps1 setup           once: FFmpeg's libraries and the browser engine for the console (fetches their sources)
#   .\build.ps1                 build\fruitsurf.elf
#   .\build.ps1 release         build\install-fruitsurf.elf, the installer
#   .\build.ps1 setup-pc        once, for the tests: the same for the PC
#   .\build.ps1 test            the PC tests
# Docker Desktop must be running. The app builds against FruitBasket's SDK: clone FruitBasket v0.3.3 next to this
# folder (..\FruitBasket), or set $env:FRUITBASKET to where it is. Sources and objects of the engine live in the Docker
# volume "fruitsurf-work" (or $env:FRUITSURF_WORK). $env:J: parallel jobs, 2 unless set.
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$fb = if ($env:FRUITBASKET) { $env:FRUITBASKET } else { Join-Path $here '..\FruitBasket' }
if (-not (Test-Path (Join-Path $fb 'sdk\app.mk'))) {
    throw "FruitBasket not found at $fb. Run: git clone --branch v0.3.3 https://github.com/hadobedo/FruitBasket `"$fb`""
}
$fb = (Resolve-Path $fb).Path
$work = if ($env:FRUITSURF_WORK) { $env:FRUITSURF_WORK } else { 'fruitsurf-work' }
$jobs = if ($env:J) { $env:J } else { '2' }
$image = 'fruitsurf-build:0.50'
if (-not (docker images -q $image)) {
    docker build -t $image $here
    if ($LASTEXITCODE -ne 0) { throw 'building the build image failed' }
}
$run = @('run', '--rm', '-e', "J=$jobs", '-e', 'FRUITBASKET=/FruitBasket', '-v', "${here}:/src", '-v', "${fb}:/FruitBasket:ro", '-v', "${work}:/work", '-w', '/src', $image)
if ($args.Count -gt 0 -and $args[0] -in 'setup', 'setup-pc') {
    $target = if ($args[0] -eq 'setup') { 'ps5' } else { 'pc' }
    docker @run sh -c "sh tools/ffmpeg-libs.sh $target && sh tools/engine.sh $target"
} else {
    docker @run make @args
}
if ($LASTEXITCODE -ne 0) { throw 'the build failed' }
