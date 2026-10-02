# Runtime dependencies

This local demonstration uses the following shared libraries. The packaging manifest records the actual file hashes and versions. Library license texts are included in `licenses/`; cached upstream text URLs and hashes are in `licenses/sources.json`.

- **Qt 5.15.2** (`qt-main` Conda build): LGPL-3.0-only; QtCore, QtGui, QtWidgets, QtNetwork, QtSvg and selected Windows/image/style plugins. Upstream source: https://github.com/qt/qtbase/tree/v5.15.2, https://github.com/qt/qtsvg/tree/v5.15.2, https://github.com/qt/qtimageformats/tree/v5.15.2. Qt's ANGLE, HarfBuzz and WebP notices are also retained.
- **ElaWidgetTools**, commit `454cac2d57a47d3cc28577dc817793aec1881ca7`: MIT. Source: https://github.com/Liniyous/ElaWidgetTools/tree/454cac2d57a47d3cc28577dc817793aec1881ca7.
- **ICU 73.1**: ICU/MIT license and notices, copied from the installed SDK's `share/icu/73.1/LICENSE`.
- **IJG JPEG 9e**, **libpng 1.6.39**, **zlib 1.2.13**, **zstd 1.5.6**, **OpenSSL 3.0.16**: corresponding upstream license texts retained. The manifest confirms which binaries are actually present.
- **Microsoft Visual C++ v143 runtime**: app-local runtime files from the installed Visual Studio redistributable directory. Runtime terms: https://visualstudio.microsoft.com/license-terms/vs2022-cruntime/. Distributable file information: https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution. Installed REDIST notice is retained.
- **MySQL 8.0.42 client library**: present only in the complete service directory. Its full license information, third-party notices and applicable exceptions are copied from the installed MySQL `LICENSE`. Source: https://github.com/mysql/mysql-server/tree/mysql-8.0.42. The client-only package omits this library and all service credentials.

GameNotify and these dependency libraries are separate binaries. Replace Qt/Ela runtime files with ABI-compatible versions to use modified shared libraries. Source build entry points remain in the project CMake and packaging scripts.
