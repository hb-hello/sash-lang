#!/usr/bin/env python3
"""Check file redirection with the interpreter's own streams redirected."""
import pathlib
import subprocess
import sys
import tempfile

program = str(pathlib.Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory(prefix='sash-redirection-') as directory:
    root = pathlib.Path(directory)
    script = root / 'commands.sash'
    script.write_text('''\
echo old > contents
echo new > contents
echo tail >> contents
cat < contents
echo winner > first > second
cat < first
cat < second
target = "variable-file"
echo variable > target
cat < target
echo piped | cat > pipe-file
cat < pipe-file | tr a-z A-Z
cmd early()
   echo before-return
   return 7
   echo wrong
end
early > early-file || echo early-status
cat < early-file
cmd broken()
   (1 / 0)
end
broken > error-file || echo error-status
echo wrong > absent/destination || echo open-failed
cat < absent-input || echo input-failed
echo still-original-output
cat
''')
    (root / 'input').write_text('original-input\n')
    with (root / 'input').open('rb') as stdin, \
         (root / 'output').open('wb') as stdout, \
         (root / 'errors').open('wb') as stderr:
        result = subprocess.run([program, str(script)], cwd=root, stdin=stdin,
                                stdout=stdout, stderr=stderr, timeout=10)
    assert result.returncode == 0, (root / 'errors').read_text()
    expected = ('new\ntail\nwinner\nvariable\nPIPED\nearly-status\n'
                'before-return\nerror-status\nopen-failed\ninput-failed\n'
                'still-original-output\noriginal-input\n')
    assert (root / 'output').read_text() == expected, (root / 'output').read_text()
    assert (root / 'contents').read_text() == 'new\ntail\n'
    assert (root / 'first').read_bytes() == b''
    assert (root / 'second').read_text() == 'winner\n'
    assert (root / 'error-file').read_bytes() == b''
    errors = (root / 'errors').read_text()
    assert 'absent/destination' in errors and 'absent-input' in errors, errors
    assert 'zero' in errors, errors
print('File redirection and inherited streams passed')
