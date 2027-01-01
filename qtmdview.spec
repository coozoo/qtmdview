# spectool -g -R qtmdview.spec
# rpmbuild -ba qtmdview.spec

%define name qtmdview
%define reponame qtmdview
%define version %(echo "$(curl --silent  'https://raw.githubusercontent.com/coozoo/qtmdview/main/main.cpp'|grep 'QString APP_VERSION'| tr -d ' '|grep -oP '(?<=constQStringAPP_VERSION=").*(?=\";)')")
%define build_timestamp %{lua: print(os.date("%Y%m%d"))}

Summary: Markdown viewer that is an editor when asked
Name: %{name}
Version: %{version}
Release: %{build_timestamp}%{?dist}
Source0: https://github.com/coozoo/qtmdview/archive/main.zip#/%{name}-%{version}.tar.gz

# the program GPL-3.0-only; built in from 3rdparty/: md4c MIT, litehtml BSD-3-Clause,
# gumbo Apache-2.0, qlitehtml GPL-3.0-only WITH Qt-GPL-exception-1.0
License: GPL-3.0-only AND MIT AND BSD-3-Clause AND Apache-2.0
Url: https://github.com/coozoo/qtmdview
Provides: bundled(md4c) = 0.6.0
Provides: bundled(litehtml)
Provides: bundled(gumbo-parser)

# openSUSE and Mageia by their macros; anything else (Fedora, RHEL, CentOS, openEuler) takes
# Fedora's packages: RHEL's own macro is rhel, the rhel_version that was tested here is
# openSUSE's build service's, so on RHEL nothing was built and the package came out empty
%if 0%{?suse_version} || 0%{?sle_version}
Group:          Productivity/Text/Utilities
BuildRequires:  pkgconfig(Qt6Widgets)
BuildRequires:  qt6-tools-linguist
BuildRequires:  qt6-base-devel
BuildRequires:  qt6-svg-devel
BuildRequires:  update-desktop-files
Requires(post): update-desktop-files
Requires(postun): update-desktop-files
%else
%if 0%{?mageia} || 0%{?mdkversion}
BuildRequires: qtbase6-common-devel >= 6.2
BuildRequires: lib64qt6base6-devel >= 6.2
BuildRequires: lib64qt6svg-devel >= 6.2
BuildRequires: qttools6 >= 6.2
%else
BuildRequires: qt6-qtbase-devel >= 6.2
BuildRequires: qt6-qtsvg-devel >= 6.2
BuildRequires: qt6-linguist >= 6.2
BuildRequires: gcc-c++
BuildRequires: desktop-file-utils
Requires:      desktop-file-utils
%endif
%endif

%description
A Markdown viewer that opens documents rendered, to be read; Ctrl+E shows the
source beside them, with a live preview. Tables, task lists, footnotes and
admonitions as GitHub has them, drawn by litehtml (built in): no web browser inside.

%global debug_package %{nil}

%prep
%setup -q -n %{reponame}-main

%build
%if 0%{?suse_version} || 0%{?sle_version}
    %qmake6
%else
    qmake6
%endif
%make_build

%install
%if 0%{?suse_version} || 0%{?sle_version}
    %qmake6_install
    %suse_update_desktop_file -r qtmdview Office Viewer
%else
    make INSTALL_ROOT=%{buildroot} install
    desktop-file-install \
        --dir=%{buildroot}%{_datadir}/applications \
        %{buildroot}%{_datadir}/applications/qtmdview.desktop
%endif

%post
%if 0%{?suse_version} ||  0%{?sle_version}
    %desktop_database_post
%endif

%postun
%if 0%{?suse_version} || 0%{?sle_version}
    %desktop_database_postun
%endif

%files
%license LICENSE
%doc README.md
%{_bindir}/*
%{_datadir}/*

%changelog
