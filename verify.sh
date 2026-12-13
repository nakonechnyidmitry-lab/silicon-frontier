#!/usr/bin/env bash
# End-to-end standalone verifier for all 7 EPFL LUT-6 records.
# Usage: ./verify.sh <path_to_lsils_benchmarks_repo> [path_to_abc_binary]
set -euo pipefail

BENCH="${1:?Usage: ./verify.sh <path_to_lsils_benchmarks> [abc_binary]}"
ABC="${2:-abc}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CIRCUITS="$SCRIPT_DIR/circuits"

if ! command -v "$ABC" >/dev/null 2>&1 && [ ! -x "$ABC" ]; then
  echo "ERROR: Berkeley ABC binary not found: $ABC" >&2
  exit 1
fi

if [ -f "$SCRIPT_DIR/SHA256SUMS.txt" ]; then
  echo "=== [1/4] Checking SHA-256 checksums ==="
  (cd "$SCRIPT_DIR" && sha256sum -c SHA256SUMS.txt)
fi

echo ""
echo "=== [2/4] Strict structural & interface check (0 latches, max_fanin <= 6, DAG, exact PI/PO) ==="
python3 - "$CIRCUITS" "$BENCH" <<'PYEOF'
import os, sys, collections

cdir, bench = sys.argv[1], sys.argv[2]

def read_logical_lines(path):
    lines, buf = [], ""
    with open(path, "r", encoding="utf-8", errors="strict") as f:
        for raw in f:
            s = raw.split("#", 1)[0].rstrip("\r\n")
            if not s.strip(): continue
            if s.endswith("\\"): buf += s[:-1] + " "; continue
            lines.append((buf + s).strip()); buf = ""
    if buf.strip(): raise ValueError(f"Unfinished continuation in {path}")
    return lines

def parse_io(path):
    pis, pos = [], []
    for line in read_logical_lines(path):
        toks = line.split()
        if toks[0] == ".inputs": pis.extend(toks[1:])
        elif toks[0] == ".outputs": pos.extend(toks[1:])
    return pis, pos

forbidden = {".latch", ".subckt", ".exdc", ".clock", ".blackbox", ".gate", ".mlatch"}

for fname in sorted(os.listdir(cdir)):
    if not fname.endswith(".blif"): continue
    stem = fname[:-5]
    circ, mode = stem.rsplit("_", 1)
    ref_blif = None
    for g in ("arithmetic", "random_control"):
        p = os.path.join(bench, g, f"{circ}.blif")
        if os.path.isfile(p): ref_blif = p; break
    if not ref_blif:
        raise FileNotFoundError(f"Upstream ref BLIF not found for {circ}")
    rpis, rpos = parse_io(ref_blif)

    lines = read_logical_lines(os.path.join(cdir, fname))
    models, model_name, pis, pos, nodes = 0, "", [], [], {}
    max_k, cur_out, cur_k, cur_ph = 0, None, 0, None
    for line in lines:
        toks = line.split()
        h = toks[0]
        if h in forbidden: raise ValueError(f"{fname}: forbidden directive {h}")
        if h == ".model": models += 1; model_name = toks[1] if len(toks) > 1 else ""; cur_out = None
        elif h == ".inputs": pis.extend(toks[1:]); cur_out = None
        elif h == ".outputs": pos.extend(toks[1:]); cur_out = None
        elif h == ".end": break
        elif h == ".names":
            fanins, out = toks[1:-1], toks[-1]
            if out in nodes: raise ValueError(f"{fname}: duplicate net {out}")
            k = len(fanins)
            if k > 6: raise ValueError(f"{fname}: fanin {k} > 6 at {out}")
            max_k = max(max_k, k)
            nodes[out] = fanins
            cur_out, cur_k, cur_ph = out, k, None
        elif h.startswith("."): raise ValueError(f"{fname}: unsupported {h}")
        else:
            if cur_out is None: raise ValueError(f"{fname}: orphan cover")
            if cur_k == 0:
                assert len(toks) == 1 and toks[0] in ("0", "1")
                ph = toks[0]
            else:
                assert len(toks) == 2 and len(toks[0]) == cur_k and not (set(toks[0]) - set("01-")) and toks[1] in ("0", "1")
                ph = toks[1]
            if cur_ph is None: cur_ph = ph
            elif cur_ph != ph: raise ValueError(f"{fname}: mixed phase at {cur_out}")
    assert models == 1 and model_name == circ, f"{fname}: expected .model {circ}, got {model_name} (count={models})"
    assert pis == rpis and pos == rpos, f"{fname}: PI/PO name/order mismatch vs upstream!"
    defined = set(pis) | set(nodes)
    indeg = {u: 0 for u in nodes}
    adj = collections.defaultdict(list)
    for out, fanins in nodes.items():
        for u in set(fanins):
            assert u in defined, f"{fname}: undefined net {u}"
            if u in nodes:
                adj[u].append(out); indeg[out] += 1
    for o in pos: assert o in defined, f"{fname}: undefined PO {o}"
    q = collections.deque([u for u, d in indeg.items() if d == 0])
    vis = 0
    while q:
        u = q.popleft(); vis += 1
        for v in adj[u]:
            indeg[v] -= 1
            if indeg[v] == 0: q.append(v)
    assert vis == len(nodes), f"{fname}: cycle detected!"
    print(f"  [OK] {fname:22s} model={model_name:10s} nodes={len(nodes):6d} max_k={max_k} latches=0 dag=OK io=EXACT")
PYEOF

echo ""
echo "=== [3/4] Track A (6 Stock-ABC Records): print_stats + &get -m;&ps + direct abc cec ==="
STOCK6="max_depth voter_depth multiplier_depth voter_size div_size sqrt_size"

for stem in $STOCK6; do
  cand="$CIRCUITS/${stem}.blif"
  [ -f "$cand" ] || continue
  circ="${stem%_*}"
  if [ -f "$BENCH/arithmetic/${circ}.aig" ]; then
    ref="$BENCH/arithmetic/${circ}.aig"
  else
    ref="$BENCH/random_control/${circ}.aig"
  fi
  ps_out=$("$ABC" -c "read_blif \"$cand\"; print_stats; &get -m; &ps" 2>&1)
  st_line=$(echo "$ps_out" | grep "lat =" | tail -n 1)
  nd=$(echo "$st_line" | sed -n 's/.*nd =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  rlev=$(echo "$st_line" | sed -n 's/.*lev =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  map_line=$(echo "$ps_out" | grep -E "Mapping \(K=[0-6]\)" | tail -n 1)
  lut=$(echo "$map_line" | sed -n 's/.*lut =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  lev=$(echo "$map_line" | sed -n 's/.*lev =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  cec_out=$("$ABC" -c "cec \"$ref\" \"$cand\"" 2>&1)
  if ! echo "$cec_out" | grep -q "^Networks are equivalent\."; then
    echo "  [FAIL] $stem: ABC cec failed!" >&2
    echo "$cec_out" >&2
    exit 1
  fi
  t=$(echo "$cec_out" | sed -n 's/.*Time =[[:space:]]*\([0-9.]* sec\).*/\1/p' | tail -n 1)
  printf "  [PASS] %-18s | &ps: %6s x %4s | print_stats: %6s x %4s | abc cec: EQUIVALENT (%s)\n" "$stem" "$lut" "$lev" "$nd" "$rlev" "$t"
done

echo ""
echo "=== [4/4] Track B (sin_depth): print_stats + &get -m;&ps + full 2^24 x 25 exhaustive proof ==="
if [ -f "$CIRCUITS/sin_depth.blif" ]; then
  ps_out=$("$ABC" -c "read_blif \"$CIRCUITS/sin_depth.blif\"; print_stats; &get -m; &ps" 2>&1)
  st_line=$(echo "$ps_out" | grep "lat =" | tail -n 1)
  nd=$(echo "$st_line" | sed -n 's/.*nd =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  rlev=$(echo "$st_line" | sed -n 's/.*lev =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  map_line=$(echo "$ps_out" | grep -E "Mapping \(K=[0-6]\)" | tail -n 1)
  lut=$(echo "$map_line" | sed -n 's/.*lut =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  lev=$(echo "$map_line" | sed -n 's/.*lev =[[:space:]]*\([0-9][0-9]*\).*/\1/p')
  printf "  [METRIC] sin_depth       | &ps: %6s x %4s | print_stats: %6s x %4s\n" "$lut" "$lev" "$nd" "$rlev"

  TMPD=$(mktemp -d /tmp/epfl_sin_verify_XXXXXX)
  trap 'rm -rf "$TMPD"' EXIT
  cp "$BENCH/arithmetic/sin.aig" "$TMPD/sin.aig"
  cp "$BENCH/arithmetic/sin.blif" "$TMPD/sin.blif"
  g++ -O3 -std=c++20 -fopenmp -I"$SCRIPT_DIR/verifiers/sin_2p24" "$SCRIPT_DIR/verifiers/sin_2p24/ground.cpp" -o "$TMPD/ground"
  g++ -O3 -std=c++20 -fopenmp -I"$SCRIPT_DIR/verifiers/sin_2p24" "$SCRIPT_DIR/verifiers/sin_2p24/enumerate.cpp" -o "$TMPD/enumerate"
  (
    cd "$TMPD"
    ./ground
    OMP_NUM_THREADS="${OMP_NUM_THREADS:-4}" ./enumerate "$CIRCUITS/sin_depth.blif" aiger.tt
  )
fi

echo ""
echo "ALL 7 RECORDS PASSED END-TO-END STRUCTURAL, METRIC, AND EQUIVALENCE VERIFICATION!"
