# Classifies the records of a local-transition export by the handler branch
# they take (see run.sh, census). Input: a file in the EQUIV_FORMAT 1 layout.
function val(tok){sub(/^[^=]*=/,"",tok); return tok}
/^STATE /{ph=val($8); mx=val($9)+0; bits=val($13); sess=val($14)}
/^EVENT /{kind=$3; if($2=="TIMER"){kind="TIMER"} from=$4; ms=$6; ok=$7; na=$9}
/^SUCCESSORS /{n=$2;
  if(kind=="PRS"||kind=="ARS"){
    want=(kind=="PRS")?"propose":"accept"; idx=substr(from,2)+0;
    if(ms!=sess) c=kind" stale-session";
    else if(ph!=want) c=kind" phase-moved-on(phase="ph")";
    else if(substr(bits,idx,1)=="1") c=kind" duplicate-from-same-peer";
    else { c=kind" counted ok="ok; if(kind=="PRS"&&ok=="true") c=c ((na+0>mx)?" adopts-value":" no-adopt"); c=c " successors="n }
    cnt[c]++ }
  else if(kind=="TIMER") cnt["TIMER"]++
  else if(kind=="DRQ") cnt["DRQ"]++
}
/^MSG PRS/{ if(kind=="PRQ") cnt["PRQ reply ok="$6]++ }
/^MSG ARS/{ if(kind=="ARQ") cnt["ARQ reply ok="$6]++ }
END{for(k in cnt) {print cnt[k], k; t+=cnt[k]} print t, "TOTAL"}
