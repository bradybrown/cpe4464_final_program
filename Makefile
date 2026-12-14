CC = gcc
CFLAGS = -g -Wall -Werror
OS = $(shell uname -s)
PROC = $(shell uname -p)
EXEC_SUFFIX=$(OS)-$(PROC)

ifeq ("$(OS)", "SunOS")
	OSLIB=-L/opt/csw/lib -R/opt/csw/lib -lsocket -lnsl
	OSINC=-I/opt/csw/include
	OSDEF=-DSOLARIS
else
ifeq ("$(OS)", "Darwin")
	OSLIB=
	OSINC=
	OSDEF=-DDARWIN
else
	OSLIB=
	OSINC=
	OSDEF=-DLINUX
endif
endif


all: json-server-$(EXEC_SUFFIX)

json-server-$(EXEC_SUFFIX): json-server.c json-server.h
	$(CC) $(CFLAGS) $(OSINC) $(OSLIB) $(OSDEF) -o $@ json-server.c smartalloc.c


clean:
	rm -rf json-server-* json-server-*.dSYM


handin: README
	~bellardo/bin/rcvhandin bellardo fp README json-server.c json-server.h  Makefile smartalloc.c smartalloc.h



