/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/http_script.h"

/*
 * Without line ends: two lines need a ';' between them. In the pages with
 * the first one the rows are in <main>, and a query f=1 gives them alone.
 * The whole address, as fetch() takes none with a user name in it.
 */
static const char live[] =
    "'use strict';(function g(){setTimeout(function(){"
    "if(document.hidden){g();return}"
    "fetch(location.origin+location.pathname+'?f=1&'+"
    "location.search.slice(1))"
    ".then(function(r){return r.ok?r.text():''})"
    ".then(function(t){if(t)document.querySelector('main').innerHTML=t})"
    ".catch(function(){}).then(g)},5e3)})()";

// All that others wrote is set as text, never as HTML
static const char chat[] =
    "'use strict';var d=document,w=d.getElementById('w'),"
    "l=d.getElementById('l'),x=d.getElementById('x'),n=+w.dataset.n,p='',b,t,"
    "a=encodeURIComponent(new URLSearchParams(location.search).get('a')||'');"
    "function go(){if(b)return;b=1;clearTimeout(t);var s=p,o={};p='';"
    "if(s)o={method:'POST',body:'t='+x.form.t.value+'&x='+"
    "s.replace(/[%&+]/g,encodeURIComponent)};"
    "fetch(location.origin+'/radio/chat.txt?a='+a+'&n='+n,o).then(function(r){"
    "if(r.ok)return r.text();"
    "throw r.status==429?'Too fast, wait a little':'Not sent: '+r.status})"
    ".then(function(r){var c=r.split('\\n'),h=c.shift(),i=h.indexOf(' '),"
    "m=+h.slice(0,i);if(m<n)l.textContent='';n=m;"
    "w.textContent='Here: '+h.slice(i+1);"
    "c.forEach(function(e){if(e){var q=d.createElement('p');"
    "q.textContent=e;l.prepend(q)}});if(s&&x.value==s)x.value=''})"
    ".catch(function(e){w.textContent=e}).then(function(){b=0;"
    "if(p)go();else t=setTimeout(go,d.hidden?15e3:3e3)})}"
    "if(x)x.form.onsubmit=function(e){e.preventDefault();p=x.value;"
    "if(p)go()};t=setTimeout(go,3e3)";

static const char game[] =
    "'use strict';var d=document,o=d.getElementById('o'),"
    "m=d.createElement('p'),s,e,k=[],F=['4','0','2','6','8','1','3','5','7'],"
    "W=['012','345','678','036','147','258','048','246'];"
    "function won(c){return W.some(function(w){"
    "return[].every.call(w,function(i){return s[i]==c})})}"
    "function wins(c){return F.find(function(i){if(s[i])return;s[i]=c;"
    "var y=won(c);s[i]='';return y})}"
    "function show(t){e=t;m.textContent=t||'You are X'}"
    "function draw(){k.forEach(function(b,i){b.textContent=s[i]||'\\xa0'})}"
    "function play(i){if(e)return start();if(s[i])return;s[i]='X';"
    "if(won('X'))show('You win');else{"
    "var j=wins('O')||wins('X')||F.find(function(q){return!s[q]});"
    "if(!j)show('A draw');else{s[j]='O';if(won('O'))show('The radio wins')}}"
    "draw()}"
    "function start(){s=['','','','','','','','',''];show('');draw()}"
    "F.forEach(function(q,i){var b=d.createElement('button');"
    "b.onclick=function(){play(i)};if(i%3==0)o.append(d.createElement('br'));"
    "o.append(b);k.push(b)});o.append(m);start()";

/**
 * A script.
 */
struct script {
    const char *source;
    const char *hash;
};

static const struct script scripts[HTTP_SCRIPT_NUM] = {
    [HTTP_SCRIPT_NONE] = { "", "" },
    [HTTP_SCRIPT_LIVE] = { live,
                           "Rkv0CPb5vL03zmY87eKupqjU4q/VcyDs2JJ+K0nr+Jc=" },
    [HTTP_SCRIPT_CHAT] = { chat,
                           "wEnm7V9mk09bhtW9g322de0cj3ix4mSsirRdO8itFKk=" },
    [HTTP_SCRIPT_GAME] = { game,
                           "CMmr+H1e4v9VjtmuykaPYqSSk8dQgaHm8/9k8GtI56o=" },
};

const char *httpScript_source(const uint8_t script)
{
    return scripts[script].source;
}

const char *httpScript_hash(const uint8_t script)
{
    return scripts[script].hash;
}
