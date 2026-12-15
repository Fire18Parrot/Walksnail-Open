#!/bin/sh
# minimal bc shim for the Realtek Makefile's version comparisons
awk '{ gsub(/>=/," >= "); gsub(/<=/," <= "); gsub(/>/," > "); gsub(/</," < "); gsub(/==/," == ");
       if ($0 ~ / >= /) { split($0,a," >= "); printf "%d\n", (a[1]+0 >= a[2]+0); }
       else if ($0 ~ / <= /) { split($0,a," <= "); printf "%d\n", (a[1]+0 <= a[2]+0); }
       else if ($0 ~ / > /) { split($0,a," > "); printf "%d\n", (a[1]+0 > a[2]+0); }
       else if ($0 ~ / < /) { split($0,a," < "); printf "%d\n", (a[1]+0 < a[2]+0); }
       else if ($0 ~ / == /) { split($0,a," == "); printf "%d\n", (a[1]+0 == a[2]+0); }
       else printf "%s\n", $0 }'
