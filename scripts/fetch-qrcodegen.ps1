# Downloads the QR code generator (https://github.com/nayuki/QR-Code-generator)
# into the repository root. Pinned to a commit so that builds are reproducible
# and upstream changes only arrive when this line is edited.
$ErrorActionPreference = 'Stop'
$commit = '9a217d443937f60cc56c1458c39a211d7f2d3af5'

$root = Split-Path $PSScriptRoot -Parent
foreach ($file in 'qrcodegen.hpp', 'qrcodegen.cpp') {
    Invoke-WebRequest "https://raw.githubusercontent.com/nayuki/QR-Code-generator/$commit/cpp/$file" -OutFile (Join-Path $root $file)
}
