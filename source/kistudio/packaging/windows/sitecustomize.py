#
# KiStudio for Windows: where Python packages installed for KiCad are found.
#
# This program is free software: you can redistribute it and/or modify it under the terms
# of the GNU General Public License as published by the Free Software Foundation, either
# version 3 of the License, or (at your option) any later version.
#
# KiCad's Windows installer has a sitecustomize.py (by Mark Roszko, KiCad Developers) that
# makes KiCad's Python use Documents\KiCad\<series>\3rdparty as its "user" location: that
# is where "pip install" from the KiCad Command Prompt puts packages, and where plugins
# from the Plugin and Content Manager expect their Python parts (KiKit's backend, for
# one).  KiStudio shares KiCad's settings and plugins, so it uses the same location; this
# is the same arrangement, without changing the rest of the search path.
#

import os
import site
import sys


def _documents_folder():
    from ctypes import create_unicode_buffer, windll, wintypes

    CSIDL_PERSONAL = 5
    SHGFP_TYPE_CURRENT = 0
    buffer = create_unicode_buffer(wintypes.MAX_PATH)
    windll.shell32.SHGetFolderPathW(0, CSIDL_PERSONAL, 0, SHGFP_TYPE_CURRENT, buffer)
    return buffer.value


def _kicad_series(program):
    """'10.0' from kicad.exe's product version, '' when it cannot be read."""
    from ctypes import byref, c_uint, c_void_p, create_string_buffer, windll, wstring_at

    size = windll.version.GetFileVersionInfoSizeW(program, None)

    if not size:
        return ""

    data = create_string_buffer(size)
    windll.version.GetFileVersionInfoW(program, None, size, data)
    pointer = c_void_p(0)
    length = c_uint(0)

    if not windll.version.VerQueryValueW(data, "\\VarFileInfo\\Translation", byref(pointer), byref(length)) or not length.value:
        return ""

    translation = (c_uint * 1).from_address(pointer.value)[0]
    key = "\\StringFileInfo\\%04x%04x\\ProductVersion" % (translation & 0xFFFF, translation >> 16)

    if not windll.version.VerQueryValueW(data, key, byref(pointer), byref(length)) or not length.value:
        return ""

    parts = wstring_at(pointer.value, length.value - 1).split(".")
    return ".".join(parts[:2]) if len(parts) >= 2 else ""


def _use_kicad_user_location():
    if sys.prefix != sys.base_prefix:  # a virtual environment keeps its own
        return

    here = os.path.dirname(os.path.realpath(__file__))
    series = _kicad_series(os.path.normpath(os.path.join(here, "..", "..", "kicad.exe")))

    if not series:
        return

    user_base = os.path.join(_documents_folder(), "KiCad", series, "3rdparty")
    user_site = os.path.join(user_base, "Python" + sys.winver.replace(".", ""), "site-packages")

    # pip installs where these say ("pip install" and "pip install --user" alike end up
    # here when run with this Python), and the packages there are found.
    os.environ["PYTHONUSERBASE"] = user_base
    site.USER_BASE = user_base
    site.USER_SITE = user_site
    site.addsitedir(user_site)


try:
    _use_kicad_user_location()
except Exception:  # never stop Python from starting
    pass
