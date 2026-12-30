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

%if 0%{?fedora} || 0%{?rhel_version} || 0%{?centos_version}
BuildRequires: qt6-qtbase-devel >= 6.2
BuildRequires: qt6-linguist >= 6.2
BuildRequires: gcc-c++
BuildRequires: desktop-file-utils
Requires:      desktop-file-utils
%endif
%if 0%{?suse_version} || 0%{?sle_version}
Group:          Productivity/Text/Utilities
BuildRequires:  pkgconfig(Qt6Widgets)
BuildRequires:  qt6-tools-linguist
BuildRequires:  qt6-base-devel
BuildRequires:  update-desktop-files
Requires(post): update-desktop-files
Requires(postun): update-desktop-files
%endif
%if 0%{?mageia} || 0%{?mdkversion}
BuildRequires: qtbase6-common-devel >= 6.2
BuildRequires: lib64qt6base6-devel >= 6.2
BuildRequires: qttools6 >= 6.2
%endif

%description
A Markdown viewer that opens documents rendered, to be read; Ctrl+E shows the
source beside them, with a live preview. Tables, task lists, footnotes and
admonitions as GitHub has them, drawn by litehtml (built in): no web browser inside.

%global debug_package %{nil}

%prep
%setup -q -n %{reponame}-main

%build
%if 0%{?fedora} || 0%{?rhel_version} || 0%{?centos_version} || 0%{?mageia}
    qmake6
    %make_build
%endif
%if 0%{?suse_version} || 0%{?sle_version} || 0%{?mdkversion}
    %qmake6
    %make_build
%endif

%install
%if 0%{?fedora} || 0%{?rhel_version} || 0%{?centos_version} || 0%{?mageia} || 0%{?mdkversion}
    make INSTALL_ROOT=%{buildroot} install
    desktop-file-install \
        --dir=%{buildroot}%{_datadir}/applications \
        %{buildroot}%{_datadir}/applications/qtmdview.desktop
%endif
%if 0%{?suse_version} || 0%{?sle_version}
    %qmake6_install
    %suse_update_desktop_file -r qtmdview Office Viewer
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
