// The bookmark: runs inside whatever page it is clicked on, so it holds no
// secret and the site could change anything it does. It finds the page's
// text, opens the player (a window of omareader's own, which the site can't
// look into), hands it the text, and lights up the words the player says are
// being heard. It loads nothing, sends nothing over the network itself, and
// leaves the page's own elements as they are: words are lit with the CSS
// Custom Highlight API, which draws over the text without touching it.
//
// Lines that are only a comment are dropped when the bookmark is made.
(function () {
  'use strict';
  const ORIGIN = __ORIGIN__;
  const STRINGS = __STRINGS__;
  const PROTOCOL = 1;
  const MAX_CHARACTERS = 400000;
  const MAX_PARAGRAPHS = 4000;
  const KEY = '__omareaderEnd';

  // Clicked again, it starts over.
  try { if (typeof window[KEY] === 'function') window[KEY](); } catch (e) {}

  // Finding the text.

  const NEVER = 'script,style,noscript,template,button,select,textarea,input,svg,canvas,video,audio,iframe,object,rt,rp,' +
    '[hidden],[aria-hidden="true"]';
  const NOT_ARTICLE = NEVER + ',nav,aside,footer,form,dialog,pre,figure,' +
    '[role="navigation"],[role="complementary"],[role="banner"],[role="contentinfo"],[role="dialog"],[role="search"],' +
    '.mw-editsection,.reflist';
  const CLUTTER = new RegExp('(^|[\\s_-])(ads?|advert\\w*|banner|breadcrumbs?|byline|comments?|cookies?|consent|' +
    'disqus|footer|gdpr|menu|nav\\w*|newsletter|pagination|popup|promo\\w*|related|share|sharing|sidebar|social|' +
    'sponsor\\w*|subscribe|toc)([\\s_-]|$)', 'i');
  // Invisible characters that would break a word in two for the voice.
  const DROPPED = /[\u00ad\u200b\u2060\ufeff]/;

  function hidden(element, style) {
    if (style.display === 'none' || style.visibility === 'hidden') return true;
    // Text only screen readers are meant to find, tucked into a dot.
    return style.position === 'absolute' && element.offsetWidth <= 1 && element.offsetHeight <= 1;
  }

  // The paragraphs under root: each one's text with its spaces collapsed,
  // and for every character of it the text node and offset it came from.
  // With range, only what is inside it. strict leaves out what isn't part of
  // an article, and tidy also what the page's own names call clutter.
  function paragraphsIn(root, range, strict, tidy) {
    const out = [];
    let current = null;
    let block = null;
    let breaks = 0;
    const blocks = new Map();
    const finish = () => {
      if (current) {
        while (current.text.endsWith(' ')) current.text = current.text.slice(0, -1);
        if (/[\p{L}\p{N}]/u.test(current.text)) out.push(current);
      }
      current = null;
    };
    const blockOf = (element) => {
      if (blocks.has(element)) return blocks.get(element);
      const inline = /^(inline|contents|ruby)/.test(getComputedStyle(element).display);
      const found = inline && element.parentElement ? blockOf(element.parentElement) : element;
      blocks.set(element, found);
      return found;
    };
    const accept = (node) => {
      if (node.nodeType === Node.TEXT_NODE)
        return !range || range.intersectsNode(node) ? NodeFilter.FILTER_ACCEPT : NodeFilter.FILTER_REJECT;
      if (node.matches(strict ? NOT_ARTICLE : NEVER)) return NodeFilter.FILTER_REJECT;
      if (hidden(node, getComputedStyle(node))) return NodeFilter.FILTER_REJECT;
      if (strict && node.tagName === 'SUP' && /^\W*(\d{1,3}|[a-z])\W*$/i.test(node.textContent))
        return NodeFilter.FILTER_REJECT;
      if (tidy && !/^(HTML|BODY|MAIN|ARTICLE)$/.test(node.tagName) &&
          CLUTTER.test((node.getAttribute('class') || '') + ' ' + node.id))
        return NodeFilter.FILTER_REJECT;
      return NodeFilter.FILTER_ACCEPT;
    };
    const walker = document.createTreeWalker(root, NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT, {acceptNode: accept});
    for (let node = walker.nextNode(); node; node = walker.nextNode()) {
      if (node.nodeType !== Node.TEXT_NODE) {
        // Two line breaks in a row are how some pages part paragraphs.
        if (node.tagName === 'BR') {
          if (++breaks > 1) finish();
          else if (current && !current.text.endsWith(' ')) add(current, ' ', node.previousSibling, null);
        }
        continue;
      }
      if (!node.parentElement) continue;
      const own = blockOf(node.parentElement);
      if (own !== block) {
        finish();
        block = own;
      }
      const data = node.data;
      const from = range && node === range.startContainer ? range.startOffset : 0;
      const to = range && node === range.endContainer ? range.endOffset : data.length;
      const link = !!node.parentElement.closest('a');
      const parts = [];
      for (let i = from; i < to; ++i) {
        const c = data[i];
        if (DROPPED.test(c)) continue;
        const space = /\s/.test(c);
        if (!current) {
          if (space) continue;
          const heading = node.parentElement.closest('h1,h2,h3,h4,h5,h6');
          current = {text: '', nodes: [], offsets: [], links: 0, block: own,
                     level: heading ? Number(heading.tagName[1]) : 0};
        }
        const last = parts.length ? parts[parts.length - 1] : current.text.slice(-1);
        if (space && last === ' ') continue;
        parts.push(space ? ' ' : c);
        current.nodes.push(node);
        current.offsets.push(i);
        if (!space) {
          breaks = 0;
          if (link) ++current.links;
        }
      }
      if (current) current.text += parts.join('');
    }
    finish();
    return out;

    function add(paragraph, c, node, offset) {
      paragraph.text += c;
      paragraph.nodes.push(node);
      paragraph.offsets.push(offset);
    }
  }

  // Whether a paragraph reads like prose rather than a menu or a caption.
  const prose = (p) => p.text.length >= 60 && p.links < p.text.length / 2;
  const sum = (list) => list.reduce((total, p) => total + p.text.length, 0);

  // The element that holds the article: starting where the page itself says
  // it is, down through whatever holds nearly all of the prose.
  function articleParagraphs(tidy) {
    const all = paragraphsIn(document.body, null, true, tidy);
    const good = all.filter(prose);
    const total = sum(good);
    if (!total) return all.filter((p) => p.links < p.text.length / 2);
    let root = document.body;
    for (const selector of ['[itemprop~="articleBody"]', 'article,[role="article"]', 'main,[role="main"]']) {
      let best = null;
      let most = 0;
      for (const element of document.querySelectorAll(selector)) {
        const size = sum(good.filter((p) => element.contains(p.block)));
        if (size > most) {
          most = size;
          best = element;
        }
      }
      if (most >= total * 0.4) {
        root = best;
        break;
      }
    }
    for (;;) {
      const here = good.filter((p) => root.contains(p.block));
      const child = Array.from(root.children).find((c) => {
        const inside = here.filter((p) => c.contains(p.block));
        return sum(inside) >= sum(here) * 0.92 && (inside.length > 1 || inside.length === here.length);
      });
      if (!child || here.some((p) => p.block === root || p.block === child)) break;
      root = child;
    }
    // Headings and short lines stay; runs of links don't.
    return all.filter((p) => root.contains(p.block) && (p.level || p.links < p.text.length * 0.6));
  }

  function collect() {
    const selection = window.getSelection();
    let found = [];
    const selected = selection && !selection.isCollapsed ? selection.toString() : '';
    if (selected.trim()) {
      for (let i = 0; i < selection.rangeCount; ++i) {
        const range = selection.getRangeAt(i).cloneRange();
        let root = range.commonAncestorContainer;
        if (root.nodeType !== Node.ELEMENT_NODE) root = root.parentElement;
        if (root) found = found.concat(paragraphsIn(root, range, false, false));
      }
    } else if (document.body) {
      found = articleParagraphs(true);
      // A page whose names put the article itself among the clutter.
      if (sum(found) < 200) {
        const all = articleParagraphs(false);
        if (sum(all) > sum(found)) found = all;
      }
    }
    let size = 0;
    const kept = [];
    for (const p of found) {
      if (kept.length === MAX_PARAGRAPHS || size >= MAX_CHARACTERS) break;
      if (size + p.text.length > MAX_CHARACTERS) {
        if (!kept.length) kept.push(Object.assign({}, p, {text: p.text.slice(0, MAX_CHARACTERS)}));
        return {paragraphs: kept, cut: true, selected};
      }
      kept.push(p);
      size += p.text.length;
    }
    return {paragraphs: kept, cut: kept.length < found.length, selected};
  }

  const found = collect();

  let player = null;
  let ready = false;
  let reading = false;
  let opened = 0;
  let watch = 0;

  // The small bar on the page.

  const host = document.createElement('div');
  const shadow = host.attachShadow({mode: 'closed'});
  // Set through the CSS object model, which a page's content policy allows.
  host.style.cssText = 'all:initial;position:fixed;right:16px;bottom:16px;z-index:2147483647';
  try {
    const sheet = new CSSStyleSheet();
    sheet.replaceSync('div{display:flex;flex-wrap:wrap;gap:8px;align-items:center;width:min(340px,100vw - 58px);padding:10px 12px;' +
      'background:#16161a;color:#e4e4e7;border:1px solid #2a2a30;font:14px/1.4 system-ui,sans-serif}' +
      'span{flex:1 1 140px}button{font:inherit;color:#e4e4e7;background:#1f1f24;border:1px solid #2a2a30;' +
      'padding:4px 10px;cursor:pointer}[hidden]{display:none}');
    shadow.adoptedStyleSheets = [sheet];
  } catch (e) {}
  const box = shadow.appendChild(document.createElement('div'));
  const label = box.appendChild(document.createElement('span'));
  label.setAttribute('role', 'status');
  const button = (text, action) => {
    const b = box.appendChild(document.createElement('button'));
    b.type = 'button';
    b.textContent = text;
    b.hidden = true;
    b.addEventListener('click', (event) => { if (event.isTrusted) action(); });
    return b;
  };
  const openButton = button(STRINGS.open, () => openPlayer());
  const copyButton = button(STRINGS.copy, () => copyText());
  const toggleButton = button(STRINGS.pause, () => say({type: 'toggle'}));
  const stopButton = button(STRINGS.stop, () => end(true));
  const closeButton = button(STRINGS.close, () => end(true));
  const show = (text, buttons) => {
    label.textContent = STRINGS.name + ': ' + text;
    for (const b of [openButton, copyButton, toggleButton, stopButton, closeButton]) b.hidden = !buttons.includes(b);
  };

  // The words on the page.

  let wordLight = null;
  let sentenceLight = null;
  let lightSheet = null;
  let lastRange = null;

  function prepareLights(accent, accentText) {
    if (!/^#[0-9a-f]{6}$/i.test(accent) || !/^(black|white)$/.test(accentText)) return;
    if (lightSheet || !window.CSS || !CSS.highlights) return;
    try {
      lightSheet = new CSSStyleSheet();
      lightSheet.replaceSync('::highlight(omareader-sentence){background-color:' + accent + '40}' +
        '::highlight(omareader-word){background-color:' + accent + ';color:' + accentText + '}');
      document.adoptedStyleSheets = Array.from(document.adoptedStyleSheets).concat(lightSheet);
      sentenceLight = new Highlight();
      wordLight = new Highlight();
      wordLight.priority = 1;
      CSS.highlights.set('omareader-sentence', sentenceLight);
      CSS.highlights.set('omareader-word', wordLight);
    } catch (e) {
      lightSheet = null;
    }
  }

  function rangeFor(paragraph, start, end) {
    const p = found.paragraphs[paragraph];
    if (!p || !(start >= 0) || !(end > start) || end > p.nodes.length) return null;
    // A space made from a line break has no place of its own.
    while (start < end && p.offsets[start] === null) ++start;
    while (end > start && p.offsets[end - 1] === null) --end;
    if (end <= start) return null;
    const first = p.nodes[start];
    const last = p.nodes[end - 1];
    // The page may have replaced its text since.
    if (!first.isConnected || !last.isConnected) return null;
    try {
      const range = document.createRange();
      range.setStart(first, p.offsets[start]);
      range.setEnd(last, p.offsets[end - 1] + 1);
      return range;
    } catch (e) {
      return null;
    }
  }

  const onScreen = (range) => {
    const r = range.getBoundingClientRect();
    return r.bottom > 0 && r.top < window.innerHeight;
  };

  // Keeps the voice in view, unless the reader has scrolled away from it.
  function follow(range) {
    const away = lastRange && !onScreen(lastRange);
    lastRange = range;
    if (away) return;
    const r = range.getBoundingClientRect();
    if (r.top > window.innerHeight * 0.1 && r.bottom < window.innerHeight * 0.8) return;
    let scroller = range.startContainer.parentElement;
    while (scroller && scroller !== document.body && scroller !== document.documentElement &&
           !(scroller.scrollHeight > scroller.clientHeight + 1 &&
             /auto|scroll/.test(getComputedStyle(scroller).overflowY)))
      scroller = scroller.parentElement;
    const target = scroller && scroller !== document.body && scroller !== document.documentElement ? scroller : window;
    // At once rather than smoothly, so the next word isn't measured half way.
    target.scrollBy(0, r.top - window.innerHeight * 0.3);
  }

  function light(m) {
    const word = rangeFor(m.paragraph, m.start, m.end);
    if (!wordLight) return;
    wordLight.clear();
    sentenceLight.clear();
    const sentence = rangeFor(m.paragraph, m.from, m.to);
    if (sentence) sentenceLight.add(sentence);
    if (word) wordLight.add(word);
    if (word || sentence) follow(word || sentence);
  }

  function darken() {
    if (wordLight) wordLight.clear();
    if (sentenceLight) sentenceLight.clear();
  }

  // Clicking a word reads from there, unless the click meant something else.
  function onClick(event) {
    if (!event.isTrusted || !reading || event.button || event.ctrlKey || event.metaKey || event.shiftKey ||
        event.altKey || event.defaultPrevented || !event.target.closest || !getSelection().isCollapsed ||
        event.target.closest('a,button,input,textarea,select,label,summary,video,audio,[role="button"],[onclick],' +
                             '[contenteditable]'))
      return;
    const at = document.caretPositionFromPoint ? document.caretPositionFromPoint(event.clientX, event.clientY)
      : document.caretRangeFromPoint ? document.caretRangeFromPoint(event.clientX, event.clientY) : null;
    if (!at) return;
    const node = at.offsetNode || at.startContainer;
    const offset = at.offsetNode ? at.offset : at.startOffset;
    for (let i = 0; i < found.paragraphs.length; ++i) {
      const p = found.paragraphs[i];
      let n = p.nodes.indexOf(node);
      if (n < 0) continue;
      while (n + 1 < p.nodes.length && p.nodes[n] === node && p.offsets[n] < offset) ++n;
      // The nearest character to a click in the margin isn't what was clicked.
      const near = rangeFor(i, Math.max(0, n - 1), Math.min(p.nodes.length, n + 1));
      const hit = near && Array.from(near.getClientRects()).some((r) => event.clientX >= r.left - 6 &&
        event.clientX <= r.right + 6 && event.clientY >= r.top - 4 && event.clientY <= r.bottom + 4);
      if (hit) say({type: 'seek', paragraph: i, offset: n});
      return;
    }
  }

  // The player.

  // Only ever to omareader's own address: a window that has gone elsewhere
  // gets nothing.
  function say(message) {
    if (player) player.postMessage(Object.assign({omareader: PROTOCOL}, message), ORIGIN);
  }

  function openPlayer() {
    player = window.open(ORIGIN + '/player', 'omareader', 'popup,width=460,height=680');
    opened = Date.now();
    if (!player) {
      show(STRINGS.blocked, [openButton, closeButton]);
      return;
    }
    show(STRINGS.waiting, [closeButton]);
    clearInterval(watch);
    watch = setInterval(check, 500);
  }

  function check() {
    if (ready) {
      if (player.closed) end(false);
      return;
    }
    // A site that isolates its windows is told the player is closed, and the
    // player that nobody opened it. The text can still go by hand.
    const waited = Date.now() - opened;
    if (waited > 8000 || (player.closed && waited > 1500)) {
      clearInterval(watch);
      show(STRINGS.unanswered, [copyButton, closeButton]);
    }
  }

  function copyText() {
    const text = found.paragraphs.map((p) => p.text).join('\n\n');
    const failed = () => show(STRINGS.uncopied, [closeButton]);
    if (!navigator.clipboard) return failed();
    navigator.clipboard.writeText(text).then(() => show(STRINGS.copied, [copyButton, closeButton]), failed);
  }

  function onMessage(event) {
    if (!player || event.source !== player || event.origin !== ORIGIN) return;
    const m = event.data;
    if (!m || m.omareader !== PROTOCOL) return;
    if (m.type === 'ready') {
      ready = true;
      clearInterval(watch);
      watch = setInterval(check, 500);
      say({type: 'text', title: document.title, language: document.documentElement.lang || '', cut: found.cut,
           paragraphs: found.paragraphs.map((p) => ({text: p.text, level: p.level}))});
      show(STRINGS.confirm, [closeButton]);
    } else if (m.type === 'accepted') {
      // A browser selection paints over the highlight. Leave any newer
      // selection the reader made while the player was opening alone.
      const selection = window.getSelection();
      if (found.selected && selection && selection.toString() === found.selected) selection.removeAllRanges();
      prepareLights(String(m.accent), String(m.accentText));
    } else if (m.type === 'word') {
      light(m);
    } else if (m.type === 'state') {
      reading = m.state !== 'stopped';
      if (!reading) {
        darken();
        lastRange = null;
      }
      toggleButton.textContent = m.state === 'playing' || m.state === 'preparing' ? STRINGS.pause : STRINGS.play;
      if (typeof STRINGS[m.state] === 'string') show(STRINGS[m.state], reading ? [toggleButton, stopButton] : [closeButton]);
    }
  }

  function end(closePlayer) {
    clearInterval(watch);
    window.removeEventListener('message', onMessage);
    document.removeEventListener('click', onClick);
    darken();
    if (lightSheet) {
      CSS.highlights.delete('omareader-word');
      CSS.highlights.delete('omareader-sentence');
      document.adoptedStyleSheets = Array.from(document.adoptedStyleSheets).filter((s) => s !== lightSheet);
    }
    host.remove();
    if (closePlayer && player && !player.closed) player.close();
    delete window[KEY];
  }

  document.documentElement.appendChild(host);
  window[KEY] = () => end(false);
  if (!found.paragraphs.length) {
    show(STRINGS.nothing, [closeButton]);
    return;
  }
  window.addEventListener('message', onMessage);
  document.addEventListener('click', onClick);
  openPlayer();
})();
