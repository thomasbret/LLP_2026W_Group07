# Builds and tests the allocator inside a Linux gcc container (Docker Desktop
# must be running). Useful on Windows, where there is no native gcc/make.
#
# Run from the project folder:
#   powershell -ExecutionPolicy Bypass -File .\docker-check.ps1
#
# Or run a single make target:
#   powershell -ExecutionPolicy Bypass -File .\docker-check.ps1 run HEAP_SIZE=4096
#   powershell -ExecutionPolicy Bypass -File .\docker-check.ps1 step HEAP_SIZE=4096
#
# The same commands work by hand, one at a time:
#   docker run --rm -v "${PWD}:/src" -w /src gcc:14 make test
#   docker run --rm -v "${PWD}:/src" -w /src gcc:14 make debug
#   docker run --rm -v "${PWD}:/src" -w /src gcc:14 make HEAP_SIZE=4096 test
#   docker run --rm -v "${PWD}:/src" -w /src gcc:14 make HEAP_SIZE=4096 debug
#   docker run --rm -v "${PWD}:/src" -w /src gcc:14 make HEAP_SIZE=4096 run

$image = "gcc:14"
$root  = $PSScriptRoot

function Invoke-Make([string[]]$makeArgs) {
    Write-Host ""
    Write-Host "=== make $($makeArgs -join ' ')" -ForegroundColor Cyan
    # Out-Host: show the output instead of returning it from the function.
    docker run --rm -v "${root}:/src" -w /src $image make @makeArgs | Out-Host
    return $LASTEXITCODE
}

docker info *> $null
if ($LASTEXITCODE -ne 0) {
    Write-Host "Docker is not running. Start Docker Desktop and try again." -ForegroundColor Red
    exit 1
}

if ($args -contains "step") {
    # The step demo waits for Enter: the container needs the keyboard (-it),
    # and its output must go straight to the terminal, not through a function.
    docker run --rm -it -v "${root}:/src" -w /src $image make @args
    exit $LASTEXITCODE
}

if ($args.Count -gt 0) {
    exit (Invoke-Make $args)
}

$checks = @(
    @("test"),
    @("debug"),
    @("HEAP_SIZE=4096", "test"),
    @("HEAP_SIZE=4096", "debug")
)

$failed = @()
foreach ($c in $checks) {
    if ((Invoke-Make $c) -ne 0) {
        $failed += "make $($c -join ' ')"
    }
}

Write-Host ""
if ($failed.Count -eq 0) {
    Write-Host "All checks passed." -ForegroundColor Green
    exit 0
}
Write-Host "Failed:" -ForegroundColor Red
$failed | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
exit 1
