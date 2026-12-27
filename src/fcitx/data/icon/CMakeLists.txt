set(icon_dir "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
install(FILES scalable/apps/vos-input-vi.svg scalable/apps/vos-input-us.svg
              scalable/apps/vos-menu-keyboard.svg
              scalable/apps/vos-menu-settings.svg
              scalable/apps/vos-menu-restart.svg
              scalable/apps/vos-menu-exit.svg
              scalable/apps/vos-arrow-down.svg
              scalable/apps/vos-arrow-up.svg
        DESTINATION "${icon_dir}")

# Point both stock icon names used by launchers and dialogs to the red V.
foreach(icon_name fcitx org.fcitx.Fcitx5)
    install(FILES scalable/apps/vos-input-vi.svg DESTINATION "${icon_dir}"
            RENAME "${icon_name}.svg")
endforeach()
