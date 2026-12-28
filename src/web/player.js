// The player: omareader's own window, where a page's text is shown, agreed
// to and heard. The page that opened it is a stranger. All it can do is post
// messages, and all those can do is offer a text, once, and once the reader
// has agreed to it, pause it or ask for another word of it. The token that
// lets this window ask the server for a voice never leaves it.
'use strict';

const PROTOCOL = 1;
const MAX_CHARACTERS = 500000;
const MAX_PARAGRAPHS = 5000;
// How many sentences are fetched past the one being heard.
const AHEAD = 3;
// How long Read aloud stays off after a text arrives, so a page can't open
// this window under a double click already on its way.
const SETTLE = 700;

const $ = (id) => document.getElementById(id);
const STRINGS = JSON.parse(document.body.dataset.strings);
const TOKEN = document.body.dataset.token;

let page = null;      // the origin of the page the text came from, once it has
let text = null;      // {title, language, cut, paragraphs: [{text, level}]}
let agreed = false;

let session = null;   // {id, voice, sentences: [[paragraph, start, end, [[start, length]]]]}
let state = 'stopped';
let audio = null;
let timeline = [];    // what is scheduled: {sentence, begin, offset, end, words}
let sources = [];
let endsAt = 0;       // when everything scheduled has been heard, on the audio's clock
let cursor = 0;       // the next sentence to fetch
let firstWord = 0;    // the word to start it at
let here = {sentence: 0, word: -1};
let run = 0;          // counts readings, so what an old one fetched is dropped
let fetching = null;

function section(id) {
  for (const name of ['waiting', 'confirm', 'paste', 'reader']) $(name).hidden = name !== id;
}

function fail(message) {
  $('error').textContent = message || '';
  $('error').hidden = !message;
}

// The page that opened this window.

function tell(message) {
  // A page without an origin of its own (a file, a sandbox) can't be told
  // from any other, so it isn't told anything.
  if (!window.opener || !page || page === 'null') return;
  window.opener.postMessage(Object.assign({omareader: PROTOCOL}, message), page);
}

const whole = (n) => Number.isInteger(n) && n >= 0;

// The text as this window keeps it, or null when it isn't one.
function checked(message) {
  if (!Array.isArray(message.paragraphs) || message.paragraphs.length > MAX_PARAGRAPHS) return null;
  const paragraphs = [];
  let size = 0;
  for (const p of message.paragraphs) {
    if (!p || typeof p.text !== 'string') return null;
    size += p.text.length;
    if (size > MAX_CHARACTERS) return null;
    paragraphs.push({text: p.text, level: whole(p.level) && p.level <= 6 ? p.level : 0});
  }
  if (!paragraphs.length) return null;
  return {title: typeof message.title === 'string' ? message.title.slice(0, 300) : '',
          language: typeof message.language === 'string' ? message.language.slice(0, 40) : '',
          cut: message.cut === true, paragraphs: paragraphs};
}

window.addEventListener('message', (event) => {
  if (!window.opener || event.source !== window.opener) return;
  // Whoever sent the text is the only one heard from then on, even when the
  // tab it came from has moved to another site.
  if (page === 'null' || (page !== null && event.origin !== page)) return;
  const m = event.data;
  if (!m || typeof m !== 'object') return;
  if (m.omareader !== PROTOCOL) {
    if (m.omareader !== undefined && !agreed) fail(STRINGS.oldBookmark);
    return;
  }
  if (m.type === 'text' && page === null) {
    const offered = checked(m);
    if (!offered) return;
    page = event.origin;
    text = offered;
    $('site').textContent = page === 'null' ? STRINGS.unknownSite : page;
    $('excerpt').textContent = text.paragraphs.map((p) => p.text).join(' ').slice(0, 400);
    section('confirm');
    setTimeout(() => { $('read').disabled = false; }, SETTLE);
  } else if (!agreed || state === 'stopped') {
    return;
  } else if (m.type === 'toggle') {
    toggle();
  } else if (m.type === 'seek' && whole(m.paragraph) && whole(m.offset)) {
    seek(m.paragraph, m.offset);
  }
});

// The server.

function ask(method, path, body, signal) {
  const options = {method: method, headers: {Authorization: 'Bearer ' + TOKEN}, signal: signal, cache: 'no-store'};
  if (body) {
    options.headers['Content-Type'] = 'application/json';
    options.body = JSON.stringify(body);
  }
  return fetch(path, options).then((response) => response.json().then((answer) => {
    if (response.ok) return answer;
    const error = new Error(answer.error);
    error.status = response.status;
    throw error;
  }));
}

function explain(error) {
  if (error.name === 'AbortError') return;
  if (error.status === 404) session = null;
  halt();
  setState('stopped');
  fail(error.status === 401 ? STRINGS.restarted : error.status === 404 ? STRINGS.ended
    : error.status ? error.message : STRINGS.unanswered);
}

function openSession(mine) {
  if (session) return Promise.resolve();
  return ask('POST', '/sessions', {title: text.title, language: text.language, paragraphs: text.paragraphs})
    .then((answer) => {
      // Stop may have been pressed while the server was preparing the text.
      if (mine !== run) return discard(answer.session);
      session = {id: answer.session, voice: answer.voice, sentences: answer.sentences};
    });
}

function closeSession() {
  if (!session) return;
  discard(session.id);
  session = null;
}

function discard(id) {
  // keepalive: it still goes out when the window is closing.
  fetch('/sessions/' + id, {method: 'DELETE', headers: {Authorization: 'Bearer ' + TOKEN}, keepalive: true})
    .catch(() => {});
}

// Says this window is still here, or the server would put a paused reading
// away.
setInterval(() => {
  if (session) ask('GET', '/sessions/' + session.id).catch(() => {});
}, 45000);
window.addEventListener('pagehide', stop);

// Two windows reading at once would talk over each other.
const others = new BroadcastChannel('omareader');
others.onmessage = () => { if (state === 'playing' || state === 'preparing') pause(); };

// Playing.

function setState(next) {
  if (next !== state && (next === 'playing' || next === 'preparing') && (state === 'stopped' || state === 'paused'))
    others.postMessage('reading');
  state = next;
  const going = state === 'playing' || state === 'preparing';
  $('toggle').textContent = going ? STRINGS.pause : STRINGS.play;
  $('status').textContent = STRINGS[state].replace('%1', session ? session.voice : '');
  tell({type: 'state', state: state});
}

const speakable = (n) => session.sentences[n][3].length > 0;

// Stops the sound and drops everything fetched for it.
function halt() {
  ++run;
  if (fetching) fetching.abort();
  fetching = null;
  for (const source of sources) {
    source.onended = null;
    source.stop();
  }
  sources = [];
  timeline = [];
  endsAt = 0;
}

function playFrom(sentence, word) {
  fail('');
  halt();
  cursor = sentence;
  firstWord = word;
  audio.resume();
  setState('preparing');
  fill();
}

// Starts reading, from the text agreed to or again after a stop.
function start(sentence, word) {
  fail('');
  if (!audio) audio = new AudioContext();
  audio.resume();
  setState('preparing');
  const mine = ++run;
  openSession(mine).then(() => {
    if (mine !== run) return;
    const paused = state === 'paused';
    playFrom(Math.min(sentence, session.sentences.length - 1), word);
    if (paused) pause();
  }, (error) => { if (mine === run) explain(error); });
}

function pause() {
  if (state !== 'playing' && state !== 'preparing') return;
  audio.suspend();
  setState('paused');
}

function toggle() {
  if (state === 'playing' || state === 'preparing') {
    pause();
  } else if (state === 'paused') {
    audio.resume();
    setState(timeline.length ? 'playing' : 'preparing');
    fill();
  } else {
    start(here.sentence, 0);
  }
}

function stop() {
  halt();
  closeSession();
  here = {sentence: 0, word: -1};
  light();
  setState('stopped');
}

function skip(step) {
  if (!session || state === 'stopped') return;
  let target = here.sentence + step;
  while (target >= 0 && target < session.sentences.length && !speakable(target)) target += step;
  if (target < 0 || target >= session.sentences.length) return;
  const paused = state === 'paused';
  playFrom(target, 0);
  move(target, -1);
  if (paused) pause();
}

// Reads from the word at this place in the text.
function seek(paragraph, offset) {
  if (!session || state === 'stopped') return;
  for (let n = 0; n < session.sentences.length; ++n) {
    const [p, , end, words] = session.sentences[n];
    if (p < paragraph || (p === paragraph && end <= offset) || !words.length) continue;
    const word = p === paragraph ? Math.max(0, words.findIndex((w) => w[0] + w[1] > offset)) : 0;
    playFrom(n, word);
    move(n, word);
    return;
  }
}

// Fetches the next sentence while there is little left to hear.
function fill() {
  if (fetching || !session || state === 'stopped') return;
  while (cursor < session.sentences.length && !speakable(cursor)) ++cursor;
  if (cursor >= session.sentences.length || timeline.length > AHEAD) {
    // The voice passed over everything there was.
    if (!timeline.length && state === 'preparing') finish();
    return;
  }
  const mine = run;
  const sentence = cursor;
  const request = new AbortController();
  fetching = request;
  ask('GET', '/sessions/' + session.id + '/sentences/' + sentence, null, request.signal).then((answer) => {
    if (mine !== run) return;
    fetching = null;
    if (!answer.waiting) {
      if (!answer.skipped) schedule(sentence, answer);
      ++cursor;
      firstWord = 0;
    }
    fill();
  }).catch((error) => { if (mine === run) explain(error); });
}

function schedule(sentence, answer) {
  const bytes = Uint8Array.from(atob(answer.audio), (c) => c.charCodeAt(0));
  const view = new DataView(bytes.buffer);
  const frames = bytes.length >> 1;
  const buffer = audio.createBuffer(1, Math.max(1, frames), answer.rate);
  const samples = buffer.getChannelData(0);
  for (let i = 0; i < frames; ++i) samples[i] = view.getInt16(i * 2, true) / 32768;
  const source = audio.createBufferSource();
  source.buffer = buffer;
  source.connect(audio.destination);
  const offset = firstWord > 0 && answer.words[firstWord] ? Math.min(answer.words[firstWord][0], buffer.duration) : 0;
  const begin = Math.max(audio.currentTime + 0.05, endsAt);
  source.start(begin, offset);
  source.onended = () => { sources = sources.filter((s) => s !== source); };
  sources.push(source);
  const end = begin + buffer.duration - offset;
  timeline.push({sentence: sentence, begin: begin, offset: offset, end: end, words: answer.words});
  endsAt = end + answer.pause;
  if (state === 'preparing') setState('playing');
}

// Follows the audio's own clock, so the light stays with the sound however
// late a timer fires.
setInterval(() => {
  if (state !== 'playing') return;
  const now = audio.currentTime - (audio.outputLatency || 0);
  while (timeline.length > 1 && timeline[1].begin <= now) timeline.shift();
  if (!timeline.length) {
    // Everything left was passed over by the voice.
    if (!fetching && cursor >= session.sentences.length) finish();
    return;
  }
  const entry = timeline[0];
  if (timeline.length === 1 && now >= endsAt && !fetching && cursor >= session.sentences.length) {
    finish();
    return;
  }
  if (now >= entry.begin) {
    const seconds = now - entry.begin + entry.offset;
    let word = -1;
    while (word + 1 < entry.words.length && entry.words[word + 1][0] <= seconds + 0.001) ++word;
    move(entry.sentence, word);
  }
  fill();
}, 40);

function finish() {
  stop();
  $('status').textContent = STRINGS.finished;
}

// The words.

let wordLight = null;
let sentenceLight = null;

function move(sentence, word) {
  if (sentence === here.sentence && word === here.word) return;
  here = {sentence: sentence, word: word};
  light();
}

function light() {
  if (wordLight) {
    wordLight.clear();
    sentenceLight.clear();
  }
  if (!session) return;
  const [paragraph, from, to, words] = session.sentences[here.sentence];
  const word = words[here.word];
  tell({type: 'word', paragraph: paragraph, from: from, to: to,
        start: word ? word[0] : -1, end: word ? word[0] + word[1] : -1});
  const element = $('text').children[paragraph];
  if (!element) return;
  const range = (start, end) => {
    const r = document.createRange();
    r.setStart(element.firstChild, start);
    r.setEnd(element.firstChild, end);
    return r;
  };
  const sentenceRange = range(from, to);
  if (wordLight) {
    sentenceLight.add(sentenceRange);
    if (word) wordLight.add(range(word[0], word[0] + word[1]));
  }
  const box = sentenceRange.getBoundingClientRect();
  if (box.top < 160 || box.bottom > window.innerHeight - 40) window.scrollBy(0, box.top - window.innerHeight * 0.35);
}

function showText() {
  $('title').textContent = text.title;
  $('cut').textContent = STRINGS.cut;
  $('cut').hidden = !text.cut;
  $('text').replaceChildren(...text.paragraphs.map((p) => {
    const element = document.createElement('p');
    if (p.level) element.className = 'heading';
    if (text.language) element.lang = text.language;
    // Always as text: nothing a page sends is ever markup here.
    element.appendChild(document.createTextNode(p.text));
    return element;
  }));
  if (window.CSS && CSS.highlights) {
    sentenceLight = new Highlight();
    wordLight = new Highlight();
    wordLight.priority = 1;
    CSS.highlights.set('omareader-sentence', sentenceLight);
    CSS.highlights.set('omareader-word', wordLight);
  }
}

function agree() {
  agreed = true;
  showText();
  section('reader');
  tell({type: 'accepted', accent: document.body.dataset.accent, accentText: document.body.dataset.accentText});
  start(0, 0);
}

$('read').addEventListener('click', agree);
$('cancel').addEventListener('click', () => window.close());
$('readPasted').addEventListener('click', () => {
  const paragraphs = $('pasted').value.split(/\n\s*\n/).map((p) => p.replace(/\s+/g, ' ').trim()).filter((p) => p);
  const pasted = checked({paragraphs: paragraphs.map((p) => ({text: p, level: 0}))});
  if (!pasted) return fail(paragraphs.length ? STRINGS.tooLong : STRINGS.empty);
  // From here on no page is listened to: this text is the reader's own.
  page = 'null';
  text = pasted;
  agree();
});
$('toggle').addEventListener('click', toggle);
$('stop').addEventListener('click', stop);
$('previous').addEventListener('click', () => skip(-1));
$('next').addEventListener('click', () => skip(1));
$('text').addEventListener('click', (event) => {
  if (!getSelection().isCollapsed) return;
  const at = document.caretPositionFromPoint ? document.caretPositionFromPoint(event.clientX, event.clientY)
    : document.caretRangeFromPoint(event.clientX, event.clientY);
  const node = at && (at.offsetNode || at.startContainer);
  const paragraph = node ? Array.from($('text').children).indexOf(node.parentElement) : -1;
  if (paragraph >= 0) seek(paragraph, at.offsetNode ? at.offset : at.startOffset);
});
document.addEventListener('keydown', (event) => {
  if (!agreed || event.ctrlKey || event.altKey || event.metaKey) return;
  // A focused button already answers Space.
  if (event.key === ' ' && event.target.tagName !== 'BUTTON') toggle();
  else if (event.key === 'ArrowLeft') skip(-1);
  else if (event.key === 'ArrowRight') skip(1);
  else if (event.key === 'Escape') stop();
  else return;
  event.preventDefault();
});

if (window.opener) {
  section('waiting');
  // To whoever opened this window, which says nothing but that it is here.
  window.opener.postMessage({omareader: PROTOCOL, type: 'ready'}, '*');
  setTimeout(() => { if (!text) section('paste'); }, 4000);
} else {
  section('paste');
}
