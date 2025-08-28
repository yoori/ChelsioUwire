#! /bin/bash

if [[ -f /etc/ld.so.conf.d/opensslv3.conf ]] ; then
	rm -rf /etc/ld.so.conf.d/opensslv3.conf
fi

if [[ -d /usr/opensslv3 ]] ; then
	rm -rf /usr/opensslv3
fi
