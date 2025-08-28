#! /bin/bash

sslconf="/usr/opensslv3/openssl.cnf"

sed -i '/providers = provider_sect/a ssl_conf = ssl_section\n[ssl_section]\nsystem_default = system_default_section\n[system_default_section]\noptions = ktls'  ${sslconf}

echo ""
echo "Note - OpenSSL with KTLS support has been installed at /usr/opensslv3."
