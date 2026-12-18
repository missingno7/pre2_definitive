#!/bin/bash
# Counters of implementation artifacts inherited from the reconstruction (docs/MODERNIZATION.md,
# "Measurements"). Comments are excluded where the counter is about code.
#   tools/modernize/debt_metrics.sh [DIR...]     (default: every src/ directory, and the total)
cd "$(dirname "$0")/../.."
dirs=("$@"); [ ${#dirs[@]} -eq 0 ] && dirs=(src/core src/assets src/game src/audio src/runtime src/render src/app src/platform src/shell src)
code() { sed -e 's://.*$::' -e 's:/\*.*\*/::' "$@"; }
printf "%-14s %6s %6s %6s %6s %6s %6s %6s %6s\n" dir lines regs helpers narrow hex addrs asmcmt quirks
for d in "${dirs[@]}"; do
  F=$(find "$d" \( -name "*.cpp" -o -name "*.hpp" -o -name "*.c" -o -name "*.h" \) -not -path "*/tables/*" -not -path "*/gen/*")
  lines=$(cat $F | wc -l)
  regs=$(code $F | grep -oE '\b(ax|bx|cx|dx|al|ah|bl|bh|cl|ch|dl|dh|si|di|bp)\b' | wc -l)
  helpers=$(code $F | grep -oE '\b(w16|s16|s8|b8|sar16|sar8|lo8|hi8|sx8|neg16|neg8|abs16|make16|with_lo8|with_hi8|rol16)\(' | wc -l)
  narrow=$(code $F | grep -oE 'static_cast<(u8|u16|i8|i16)>' | wc -l)
  hex=$(code $F | grep -oE '\b0x[0-9A-Fa-f]{2,}\b' | wc -l)
  addrs=$(grep -oE '\b(cs|ds|es):[0-9A-F]{3,4}h?\b|\bloc_[0-9A-F]+|\b[0-9A-F]{4}h\b' $F | wc -l)
  # An instruction in a comment: a mnemonic with a register or memory operand ("push ax", not
  # "a push of"), or one of the operand-less ones that are never English.
  asmcmt=$(grep -oE '//.*\b(mov|xchg|sar|shr|shl|sbb|adc|jnz|jz|jb|ja|jg|jl|jc|jnc|neg|inc|dec|push|pop|cmp|test)\b +(\[|(word|byte) ptr|[abcd][lhx]\b|[sd]i\b|bp\b|sp\b|[cdes]s\b)|//.*\b(cbw|cwd|lodsw|stosw|rep movs[bw])\b' $F | wc -l)
  quirks=$(code $F | grep -oE 'unreachable_quirk' | wc -l)
  printf "%-14s %6s %6s %6s %6s %6s %6s %6s %6s\n" "$d" $lines $regs $helpers $narrow $hex $addrs $asmcmt $quirks
done
