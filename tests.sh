#!/bin/sh
# Regression tests: each line is  expected-substring | walon arguments
W=${WALON:-./walon}
pass=0; fail=0
check() { exp="$1"; shift; out=$("$W" "$@" 2>&1); case "$out" in *"$exp"*) pass=$((pass+1));; *) fail=$((fail+1)); echo "FAIL: walon $* -> $out (expected: $exp)";; esac; }
check "måjhon"        house
check "tchanter"      "to sing"
check "magnî"         eats
check "måjhon"        -f fr -t wa maison
check "house"         -f wa -t en måjhon
check "house"         -f wa -t en majhon
check "maison"        -f wa -t fr måjhon
check "måjhon"        -f feller -d liege mohon
check "pexhon"        -f feller -d liege pèhon
check "pexhon"        -f feller -d namur pèchon
check "tchapea"       -f feller -d namur tchapia
check "fish"          -f feller -t en pèchon
check "black"         -f feller -t en nwêr
check "tchapia"       -f wa -t feller -d namur tchapea
check "pèhon"         -t feller -d liege fish
check "horse"         -f feller -d namur -t en tchivau
check "dog"           -f wa -t en -g "li tchén"
check '"rifondou":"måjhon"' --json house
check "rows:"         --stats
# grammar: English -> Walloon
check "Li tchén magne do pwin."            -g "the dog eats bread"
check "Dji vos inme."                      -g "I love you"
check "Mi måjhon est grande."              -g "my house is big"
check "Nos alans a Lidje dimwin."          -g "we are going to Liège tomorrow"
check "Dj' a fwin."                        -g "I am hungry"
check "Ele n' a nén magnî li peme."        -g "she did not eat the apple"
check "Dj' a veyou li tchén."              -g "I have seen the dog"
check "Dji va tchanter."                   -g "I am going to sing"
check "Wice est l' eglijhe ?"              -g "where is the church?"
check "Cwè ki vos voloz ?"                 -g "what do you want?"
check "Dji n' pou nén vini ouy."           -g "I can not come today"
# grammar: Walloon -> English
check "The dog eats some bread."           -f wa -t en -g "li tchén magne do pwin"
check "I love you."                        -f wa -t en -g "dji t' voe voltî"
check "She did not eat the apple."         -f wa -t en -g "ele n' a nén magnî li peme"
check "I am hungry."                       -f wa -t en -g "dj' a fwin"
check "The children play in the garden."   -f wa -t en -g "les efants djouwèt dins li djårdén"
check "He could not come."                 -f wa -t en -g "i n' a nén peu vini"
check "What do you want?"                  -f wa -t en -g "Cwè ki vos voloz ?"
check "Do you want to drink a beer?"       -f wa -t en -g "Est ç' ki vos voloz boere ene bire ?"
# conjugation and analysis
check "tchantrè"                           -c tchanter
check "finixhans"                          -c fini
check "tchanter (to sing), future, nos"    --analyze tchantrans
check "vey (to see), present, dji"         --analyze voe
# tenses
check "Dji tchantéve."                     -g "I used to sing"
check "Dj' årè tchanté."                   -g "I will have sung"
check "Dj' åreu tchanté."                  -g "I would have sung"
check "Dj' aveu tchanté."                  -g "I had sung"
check "Tchantez !"                         -g "sing!"
check "Tchantans !"                        -g "let's sing!"
check "Ni tchantez nén !"                  -g "don't sing!"
check "I was singing."                     -f wa -t en -g "dji tchantéve"
check "I had sung."                        -f wa -t en -g "dj' aveu tchanté"
check "I will have sung."                  -f wa -t en -g "dj' årè tchanté"
check "I would have sung."                 -f wa -t en -g "dj' åreu tchanté"
check "I had not eaten."                   -f wa -t en -g "dji n' aveu nén magnî"
check "Let's sing!"                        -f wa -t en -g "tchantans !"
check "Don't sing!"                        -f wa -t en -g "ni tchantez nén !"
check "Mi vatche a morou."                 -g "my cow died"
check "My cow died."                       -f wa -t en -g "mi vatche a morou"
check "il a morou"                         died
check "Mi vatche moûrt."                   -g "my cow is dying"
echo "passed $pass, failed $fail"
[ $fail -eq 0 ]
