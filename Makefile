.PHONY: test ls_colors bundle install clean
.SUFFIXES:

# --- Paths / files
SOURCE.d := source/
OBJECT.d := object/
LIB.d    := library/

SOURCE := main.c opts.c directive.c file_utils.c error.c dictate.c remove_all.c
OBJECT := ${SOURCE}
OBJECT := $(subst .c,.o,${OBJECT})

vpath %.o ${OBJECT.d}
vpath %.c ${SOURCE.d}
vpath %.c ${LIB.d}

OUT := vimdir

# --- Tools/Flags
ifeq (${DEBUG}, 1)
  CPPFLAGS += -DDEBUG
  
  CFLAGS.D += -Wall -Wpedantic
  ifeq (${CC}, clang)
    CFLAGS.D += -Weverything -Wno-switch-default -Wno-pre-c23-compat
  endif
  CFLAGS.D += -O0 -ggdb
  CFLAGS.D += -fsanitize=address
  
  CFLAGS   += ${CFLAGS.D}
else
  CFLAGS += -O3 -flto=auto -fomit-frame-pointer
endif

CFLAGS   += -std=c23 -D_DEFAULT_SOURCE
CPPFLAGS += -I${SOURCE.d} -I${OBJECT.d} -I${LIB.d}
LDLIBS   := 

# --- Rule Section ---
all: ${OUT}

${OUT}: ${OBJECT}
	${CC} ${CPPFLAGS} ${CFLAGS} -o $@ $(addprefix ${OBJECT.d}/,${OBJECT}) ${LDLIBS}

%.o: %.c
	${COMPILE.c} -o ${OBJECT.d}/$@ $<

test:
	vimdir --help | grep 'DEBUG BUILD'
	cmdtest --fast

ls_colors:
	tclsh script/gen_syntax_from_ls_colors.tcl > object/ls_colors.vimdir
	plug -g -e ls_colors object/ls_colors.vimdir .vim/syntax/vimdir.vim

bundle:
	tar -c .vim/ -f vimdir.tar

install: bundle
	tar -x -f vimdir.tar --dereference -C ~/

clean:
	-${RM} $(or ${OBJECT.d},#)/*
	-${RM} ${OUT}
	-${RM} vimdir.tar
