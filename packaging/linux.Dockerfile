# The oldest system Katib for Linux is meant for: glibc 2.28, from 2018.
FROM docker.io/library/almalinux:8
RUN dnf -y -q install dnf-plugins-core epel-release && dnf config-manager --set-enabled powertools \
 && dnf -y -q install gcc-toolset-14-gcc-c++ gcc-toolset-14-binutils cmake ninja-build patch xz python3.12 perl-interpreter file diffutils \
    fontconfig-devel freetype-devel dbus-devel wayland-devel wayland-protocols-devel libxkbcommon-devel libxkbcommon-x11-devel \
    libX11-devel libxcb-devel xcb-util-devel xcb-util-cursor-devel xcb-util-image-devel xcb-util-keysyms-devel \
    xcb-util-renderutil-devel xcb-util-wm-devel squashfs-tools-ng patchelf desktop-file-utils \
 && dnf clean all
ENV PATH=/opt/rh/gcc-toolset-14/root/usr/bin:$PATH LD_LIBRARY_PATH=/opt/rh/gcc-toolset-14/root/usr/lib64
