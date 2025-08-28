%define _unpackaged_files_terminate_build 0

Release: 1

%define openssldir /usr/opensslv3

Summary: Secure Sockets Layer and cryptography libraries and tools
Name: chopenssl
Version: 3.0.12
Source0: ftp://ftp.openssl.org/source/%{name}-%{version}.tar.gz
License: OpenSSL
Group: System Environment/Libraries
Provides: SSL
URL: http://www.openssl.org/
Packager: Damien Miller <djm@mindrot.org>
BuildRoot:   /var/tmp/%{name}-%{version}-root

%if %{rhel_flag}
%define debug_package %{nil}
%endif

%description
The OpenSSL Project is a collaborative effort to develop a robust,
commercial-grade, fully featured, and Open Source toolkit implementing the
Secure Sockets Layer (SSL v2/v3) and Transport Layer Security (TLS v1)
protocols as well as a full-strength general purpose cryptography library.
The project is managed by a worldwide community of volunteers that use the
Internet to communicate, plan, and develop the OpenSSL tookit and its related
documentation. 

OpenSSL is based on the excellent SSLeay library developed from Eric A.
Young and Tim J. Hudson.  The OpenSSL toolkit is licensed under an
Apache-style licence, which basically means that you are free to get and
use it for commercial and non-commercial purposes. 

This package contains the base OpenSSL cryptography and SSL/TLS 
libraries and tools.

%package devel
Summary: Secure Sockets Layer and cryptography static libraries and headers
Group: Development/Libraries
Requires: chopenssl
%description devel
The OpenSSL Project is a collaborative effort to develop a robust,
commercial-grade, fully featured, and Open Source toolkit implementing the
Secure Sockets Layer (SSL v2/v3) and Transport Layer Security (TLS v1)
protocols as well as a full-strength general purpose cryptography library.
The project is managed by a worldwide community of volunteers that use the
Internet to communicate, plan, and develop the OpenSSL tookit and its related
documentation. 

OpenSSL is based on the excellent SSLeay library developed from Eric A.
Young and Tim J. Hudson.  The OpenSSL toolkit is licensed under an
Apache-style licence, which basically means that you are free to get and
use it for commercial and non-commercial purposes. 

This package contains the the OpenSSL cryptography and SSL/TLS 
static libraries and header files required when developing applications.

%prep

%setup -q

%build 

%define CONFIG_FLAGS -Wl,-R/usr/opensslv3/lib64 --prefix=/usr/opensslv3 --openssldir=%{openssldir}

%ifarch i386 i486 i586 i686
./Configure %{CONFIG_FLAGS} linux-elf shared
%endif
%ifarch ppc
./Configure %{CONFIG_FLAGS} linux-ppc shared
%endif
%ifarch alpha
./Configure %{CONFIG_FLAGS} linux-alpha shared
%endif
%ifarch x86_64
./config %{CONFIG_FLAGS} shared enable-ktls
%endif
%ifarch aarch64
./config %{CONFIG_FLAGS} shared enable-ktls
%endif

LD_LIBRARY_PATH=`pwd` make

%install
rm -rf $RPM_BUILD_ROOT
make DESTDIR=$RPM_BUILD_ROOT install_sw
make DESTDIR=$RPM_BUILD_ROOT install_ssldirs

%clean
rm -rf $RPM_BUILD_ROOT

%files 

%attr(0755,root,root) %{openssldir}/bin/*
%attr(0755,root,root) %{openssldir}/lib64/*.so*
%attr(0755,root,root) %{openssldir}/lib64/ossl-modules/*.so*
%attr(0755,root,root) %{openssldir}/lib64/engines-3/*.so*
%attr(0755,root,root) %{openssldir}/misc/*

%config %attr(0644,root,root) %{openssldir}/openssl.cnf 
%config %attr(0644,root,root) %{openssldir}/openssl.cnf.dist
%config %attr(0644,root,root) %{openssldir}/ct_log_list.cnf.dist
%config %attr(0644,root,root) %{openssldir}/ct_log_list.cnf 
%dir %attr(0755,root,root) %{openssldir}/certs
%dir %attr(0755,root,root) %{openssldir}/misc
%dir %attr(0750,root,root) %{openssldir}/private

%files devel

%attr(0644,root,root) /usr/opensslv3/lib64/*.a
%attr(0644,root,root) /usr/opensslv3/lib64/pkgconfig/*.pc
%attr(0644,root,root) /usr/opensslv3/include/openssl/*

%post
ldconfig

%postun
ldconfig
