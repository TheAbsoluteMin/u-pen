#pragma once
#include <Arduino.h>
#include <string.h>

static const char* const DICT_WORDS[] = {
  // 1 letter
  "a","i",
  // 2 letters
  "to","of","in","it","is","be","as","at","so","we","he","by","or","on","do","if","me","my","up","an","go","no","us","am","ok","hi",
  // 3 letters
  "the","and","for","are","but","not","you","all","any","can","had","her","was","one","our","out","day","get","has","him","his","how",
  "man","new","now","old","see","two","way","who","boy","did","its","let","put","say","she","too","use","dad","mom","yes","yet","why",
  "try","run","sun","set","top","off","far","fun","got","hot","job","lot","low","may","pay","red","big","box","car","cat","dog","eat",
  "end","eye","few","fix","fly","god","gun","hat","hit","ice","key","kid","law","lay","leg","lie","map","mix","net","oil","own","pen",
  "per","pet","pie","pig","pin","pop","pot","raw","row","sad","sea","sit","six","sky","son","sum","tax","tea","ten","tie","tip","toy",
  "van","war","wet","win","yes","zoo",
  // 4 letters
  "that","with","have","this","will","your","from","they","know","want","been","good","much","some","time","very","when","come","here",
  "just","like","long","make","many","more","only","over","such","take","than","them","well","were","what","year","into","most","also",
  "back","call","came","city","down","each","even","find","first","five","food","four","free","game","gave","give","goes","gone","hand",
  "hard","head","help","high","home","hope","hour","idea","keep","kind","knew","land","last","late","left","life","line","list","live",
  "look","lost","love","made","mean","mind","miss","move","must","name","near","need","next","nice","night","note","open","part","past",
  "plan","play","read","real","rest","room","said","same","save","seen","self","send","ship","show","side","sign","size","soon","stop",
  "sure","talk","team","tell","test","then","they","told","took","town","tree","true","turn","type","unit","upon","used","user","view",
  "wait","walk","wall","week","went","west","wide","wife","wind","wish","word","work","yard","yeah","zero","zone",
  // 5 letters
  "about","after","again","below","could","every","first","found","great","house","large","learn","never","other","place","plant","point",
  "right","small","sound","spell","still","study","their","there","these","thing","think","three","water","where","which","world","would",
  "write","above","added","agree","ahead","allow","alone","along","among","apple","basic","begin","being","black","board","books","brain",
  "break","bring","build","built","carry","catch","cause","check","child","class","clean","clear","close","color","comes","court","cover",
  "cross","daily","dance","death","doing","doubt","dream","drink","drive","early","earth","eight","enjoy","enter","equal","error","event",
  "exact","exist","extra","faith","false","field","final","floor","focus","force","front","fully","funny","given","glass","going","green",
  "group","guess","happy","heart","heavy","hello","horse","human","image","index","input","issue","known","later","laugh","level","light",
  "local","logic","lucky","lunch","magic","major","match","maybe","media","metal","might","model","money","month","motor","mouse","mouth",
  "movie","music","needs","night","noise","north","noted","novel","offer","often","order","paper","party","peace","phone","photo","piece",
  "pilot","pitch","plain","plane","power","press","price","print","prior","proof","quick","quiet","quite","radio","raise","range","reach",
  "ready","refer","reply","right","river","round","route","scale","scene","scope","score","sense","serve","seven","shall","shape","share",
  "sharp","sheet","shift","short","shown","sight","since","skill","sleep","smart","smile","smoke","solid","solve","sorry","south","space",
  "speak","speed","spend","split","sport","staff","stage","stand","start","state","stick","stock","stone","store","story","style","sugar",
  "super","sweet","table","taken","taste","teach","thank","today","total","touch","track","trade","train","treat","trend","trial","truck",
  "truly","trust","truth","twice","under","union","unity","until","upper","urban","usual","valid","value","video","visit","voice","watch",
  "wheel","white","whole","whose","woman","women","words","works","worry","worth","wrong","wrote","young","yours",
  // 6+ letters
  "people","should","school","before","little","number","system","always","around","become","better","change","course","create","design",
  "during","energy","enough","family","father","friend","future","ground","health","inside","island","letter","market","matter","member",
  "memory","minute","moment","mother","nature","notice","number","object","office","online","option","person","player","please","policy",
  "public","rather","reason","record","report","result","return","review","screen","search","second","select","sensor","series","server",
  "simple","single","social","source","spring","square","status","street","string","strong","summer","supply","switch","target","thanks",
  "theory","though","toward","travel","update","useful","weight","window","winter","within","without","wonder","worker","writing","yellow",
  "another","because","between","company","control","country","current","develop","digital","example","feature","general","history",
  "however","include","machine","message","morning","network","nothing","outside","pattern","picture","problem","process","program",
  "project","provide","quality","quarter","quickly","reading","receive","request","require","science","section","service","similar",
  "special","station","student","subject","success","suggest","support","surface","teacher","testing","thought","through","together",
  "tonight","version","weather","website","welcome","working","written","computer","hardware","language","learning","personal","question",
  "software","training"
};

static const int DICT_COUNT = sizeof(DICT_WORDS) / sizeof(DICT_WORDS[0]);

static void autocorrectWord(char* wordBuf, int len, const float probs[][26]) {
  if (len <= 0 || len > 16) return;

  float bestScore = -1e9f;
  const char* bestWord = nullptr;

  for (int w = 0; w < DICT_COUNT; w++) {
    const char* cand = DICT_WORDS[w];
    if ((int)strlen(cand) != len) continue;

    float score = 0.15f * (1.0f - (float)w / (float)DICT_COUNT);
    bool valid = true;

    for (int i = 0; i < len; i++) {
      int idx = cand[i] - 'a';
      if (idx < 0 || idx >= 26) {
        valid = false;
        break;
      }
      score += logf(max(probs[i][idx], 0.005f));
    }

    if (valid && score > bestScore) {
      bestScore = score;
      bestWord = cand;
    }
  }

  if (bestWord != nullptr) {
    float rawScore = 0.0f;
    for (int i = 0; i < len; i++) {
      int idx = wordBuf[i] - 'a';
      rawScore += logf(max(probs[i][idx], 0.005f));
    }
    if (bestScore > rawScore - 2.8f) {
      memcpy(wordBuf, bestWord, len);
      wordBuf[len] = '\0';
    }
  }
}
