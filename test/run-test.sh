#!/bin/sh
# run-test.sh WINDOW-PROGRAM TEST: runs a test of a giza that has the window program.
#
# No window is shown, whatever device the test opens: SDL has its dummy driver, and there is no
# X display, without which test-xw-render-shm skips itself. The window program is that of the
# build and has a directory of its own, so that the user's one is not asked, on this machine or on
# the one that the user has logged in from. That is the home directory too, as the user can have
# defaults for windows there. The window program is stopped when the test has ended. The test fails
# if that needs force.

program=$1
shift
directory=`mktemp -d /tmp/giza-test-XXXXXX` || exit 99
numbers=$directory/numbers.txt

# this says which process it is, and becomes the window program
cat >"$directory/program.sh" <<END
#!/bin/sh
echo \$\$ >>"$numbers"
exec "$program" "\$@"
END
chmod 700 "$directory/program.sh"
SDL_VIDEO_DRIVER=dummy
GIZA_WINDOW_DIR=$directory
GIZA_WINDOW_PROGRAM=$directory/program.sh
HOME=$directory
export SDL_VIDEO_DRIVER GIZA_WINDOW_DIR GIZA_WINDOW_PROGRAM HOME
unset DISPLAY WAYLAND_DISPLAY GIZA_WINDOW_SOCKET

# Writes the numbers of the window programs of the test that are there. The number of one that has
# ended can be that of another process now, and 0 and negative ones stand for many processes.
find_programs ()
{
  test -f "$numbers" || return
  while read number; do
    case $number in
      ''|0*|1|*[!0-9]*) continue ;;
    esac
    # that script, the one with which libtool runs a program that is not installed, or the program
    case `ps -ww -o args= -p $number 2>/dev/null` in
      *" $directory/program.sh serve"|*" $program serve") echo $number ;;
      "$program serve"|"`dirname "$program"`"/*/*"`basename "$program"` serve") echo $number ;;
    esac
  done <"$numbers"
}

# Waits for some seconds until no window program of the test is there. Returns nonzero if there is.
wait_for_end ()
{
  tries=0
  while test -n "`find_programs`"; do
    test $tries -lt `expr $1 \* 10` || return 1
    sleep 0.1
    tries=`expr $tries + 1`
  done
}

# Returns nonzero if a window program did not stop, also if it is not found
finish ()
{
  is_left=0
  if "$program" stop && wait_for_end 10; then
    :
  else
    is_left=1
    for number in `find_programs`; do
      echo "The window program did not stop, and process $number is ended" >&2
      kill -KILL $number
    done
    wait_for_end 5
  fi
  rm -rf "$directory"
  return $is_left
}

trap 'finish; exit 1' 1 2 15
"$@"
status=$?
trap '' 1 2 15
finish || status=1
exit $status
