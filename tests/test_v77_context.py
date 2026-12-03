from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
ps=(root/'tools/start_ai.ps1').read_text()
j=(root/'src/jobs.c').read_text()
assert "'-np', '1'" in ps and "'-c', \"$context\"" in ps
assert '$context = 8192' in ps
# V7.9: bounded AI orchestration moved from the browser into the C job worker.
assert 'const size_t LIMIT = 2400' in j
assert 'uni_ai_call' in j and 'timeout_s' in j
print('PASS: context allocation, single slot, bounded generic AI batches, output allowance')
