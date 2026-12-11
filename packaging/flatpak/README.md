# Flatpak extension

evolution-groupwise as an extension of Evolution from Flathub
(`org.gnome.Evolution`, extension point `org.gnome.Evolution.Extension`),
the same way as evolution-etesync: Evolution and evolution-data-server
come from Flathub, the extension adds the GroupWise modules below
`/app/evolution/extensions/evolution-groupwise`.

Build (from the working tree; the build runs in `~/.cache`, the bundle
lands in `out/`):

    flatpak install --user flathub org.flatpak.Builder org.gnome.Sdk//51 \
        org.gnome.Platform//51 org.gnome.Evolution
    sh packaging/flatpak/build.sh [--install]

Install the bundle:

    flatpak install --user ./evolution-groupwise-<version>.flatpak

The modules are built against the Evolution on Flathub: when Flathub moves
Evolution to a new GNOME runtime, raise `sdk` in the manifest and rebuild.

`evolution-groupwise-open-port.sh` opens the port for the server's
immediate reports in the firewall (firewalld or ufw), which Evolution in
the Flatpak cannot do itself; it goes on the release page next to the
bundle.
