#!/bin/sh
# Writes afl-qcc and afl-q++ into <dir>: AFL++'s compiler wrapper with QNX's qcc/q++ as the
# compiler and -V<qcc target> added unless the caller passes a -V of their own.
#   mkwrapper.sh <dir> <qcc target, e.g. gcc_ntox86_64>
set -eu
dir=$1 target=$2
for lang in c cxx; do
  if [ $lang = c ]; then name=afl-qcc driver=qcc var=AFL_CC wrap=afl-gcc-fast
  else name=afl-q++ driver=q++ var=AFL_CXX wrap=afl-g++-fast; fi
  cat > "$dir/$name" <<END
#!/bin/sh
# AFL++ instrumentation with QNX's $driver for $target. Use it like $driver.
here=\$(cd "\$(dirname "\$0")" && pwd)
case " \$* " in *" -V"*) ;; *) set -- -V$target "\$@" ;; esac
$var=\${$var:-$driver} exec "\$here/$wrap" "\$@"
END
  chmod +x "$dir/$name"
done
