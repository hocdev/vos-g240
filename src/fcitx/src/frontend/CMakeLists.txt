if (ENABLE_X11)
    add_subdirectory(xim)
endif()

if (WAYLAND_FOUND OR ENABLE_DBUS)
    add_subdirectory(virtualinputcontext)
endif()

if (WAYLAND_FOUND)
    add_subdirectory(waylandim)
endif()

if (ENABLE_DBUS)
    add_subdirectory(dbusfrontend)
    # The fcitx4 and IBus compatibility frontends are not used on VOS;
    # GTK/Qt input modules talk to the DBus frontend and X apps use XIM.
endif()
