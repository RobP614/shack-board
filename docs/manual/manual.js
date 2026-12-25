/* W2MXL Shack Board user manual: numbering, contents list and cross-references.
   Runs when the page loads, in a browser and in the PDF build alike.

   Numbering
   - chapters (section.chapter > h1), sections (h2), figures (figure[id] holding .fignum) and tables (table[id]
     holding caption .tabnum) are numbered by chapter.

   Cross-references: <a class="xref" href="#id"></a> is filled in from its target, always with the number, the
   title and the page, so that no reference can read "see ." or leave the reader to search:
     a chapter            chapter 4, Reading the board, on page 22
     a section (h2)       section 8.3, The setup page does not open, on page 41
     a figure or table    Figure 3-2 on page 11        (class "near": no page, for a figure beside the text)
     a named item         "Clock" in section 4.3, Regular screens, on page 24
                          (any element with an id and a data-label: an h3, or an entry in the screen guide)
                          (class "short", for a reference from inside the same section: "Clock" on page 24)
   Classes on the link: "cap" capitalises the first letter; "num" gives the bare number only (for table cells).

   Page numbers: <span class="pg" data-ref="id"> takes its number from window.__PAGES, which the build fills in on
   its second pass (tools/manual/pages.py reads the numbers from the first-pass PDF). In a browser there are no
   pages, so the spans show a dash.

   Every problem (a reference to a missing id, a target with no number or title, a reference that came out empty)
   is pushed to window.__MANUAL_ERRORS. The build stops if that list is not empty. */
(function () {
  'use strict';
  var PAGES = window.__PAGES || null;
  var errors = window.__MANUAL_ERRORS = [];
  var each = function (list, fn) { Array.prototype.forEach.call(list, fn); };
  function pg(id) { return '<span class="pg" data-ref="' + id + '"></span>'; }
  function esc(s) { return s.replace(/&/g, '&amp;').replace(/</g, '&lt;'); }
  function titleOf(el) { return el.textContent.replace(/\s+/g, ' ').trim(); }

  // ---- numbering
  var targets = {};   // id -> { kind, num, title, parent }
  each(document.querySelectorAll('section.chapter'), function (sec, i) {
    var n = i + 1, h1 = sec.querySelector('h1'), chTitle = titleOf(h1);
    h1.insertAdjacentHTML('afterbegin', '<span class="num">' + n + '</span>');
    if (sec.id) targets[sec.id] = { kind: 'chapter', num: '' + n, title: chTitle };
    var k = 0, current = null;
    // walk the chapter in document order so that a named item knows the section it sits in
    each(sec.querySelectorAll('h2, [id][data-label]'), function (el) {
      if (el.tagName === 'H2') {
        k++;
        var t = titleOf(el);
        current = { kind: 'section', num: n + '.' + k, title: t };
        el.setAttribute('data-n', current.num);
        el.insertAdjacentHTML('afterbegin', '<span class="num">' + current.num + '</span>');
        if (el.id) targets[el.id] = current; else errors.push('section heading without an id: ' + t);
      } else {
        targets[el.id] = { kind: 'item', title: el.getAttribute('data-label'), parent: current || { kind: 'chapter', num: '' + n, title: chTitle } };
      }
    });
    var f = 0;
    each(sec.querySelectorAll('figure[id]'), function (fig) {
      var num = fig.querySelector('.fignum');
      if (!num) return;
      f++;
      num.textContent = 'Figure ' + n + '-' + f + '.';
      targets[fig.id] = { kind: 'figure', num: 'Figure ' + n + '-' + f };
    });
    var t = 0;
    each(sec.querySelectorAll('table[id]'), function (tab) {
      var num = tab.querySelector('caption .tabnum');
      if (!num) return;
      t++;
      num.textContent = 'Table ' + n + '-' + t + '.';
      targets[tab.id] = { kind: 'table', num: 'Table ' + n + '-' + t };
    });
  });
  // ---- steps: a procedure's numbers run on through a list marked "cont" (a procedure split around a picture)
  var stepN = 0;
  each(document.querySelectorAll('ol.steps'), function (ol) {
    if (!ol.classList.contains('cont')) stepN = 0;
    else if (!stepN) errors.push('a continued list of steps has no list before it');
    each(ol.children, function (li) { li.setAttribute('data-n', ++stepN); });
  });
  // ---- a callout number is never parted from the punctuation that follows it
  each(document.querySelectorAll('.c'), function (c) {
    var next = c.nextSibling;
    if (!next || next.nodeType !== 3) return;
    var m = /^[.,;:)]+/.exec(next.nodeValue);
    if (!m) return;
    var wrap = document.createElement('span');
    wrap.className = 'nb';
    c.parentNode.insertBefore(wrap, c);
    wrap.appendChild(c);
    wrap.appendChild(document.createTextNode(m[0]));
    next.nodeValue = next.nodeValue.slice(m[0].length);
  });

  // unnumbered sections (About this manual, the glossary, the quick reference card) are referred to by title
  each(document.querySelectorAll('section[id][data-title]'), function (sec) {
    targets[sec.id] = { kind: 'named', title: sec.getAttribute('data-title') };
  });

  // ---- cross-references
  function refText(id, a) {
    var t = targets[id];
    if (a.classList.contains('num')) return t.num || '';
    switch (t.kind) {
      case 'chapter': return 'chapter ' + t.num + ', ' + esc(t.title) + ', on page ' + pg(id);
      case 'section': return 'section ' + t.num + ', ' + esc(t.title) + ', on page ' + pg(id);
      case 'figure':
      case 'table': return t.num + (a.classList.contains('near') ? '' : ' on page ' + pg(id));
      case 'named': return '“' + esc(t.title) + '” on page ' + pg(id);
      case 'item':
        if (a.classList.contains('short')) return '“' + esc(t.title) + '” on page ' + pg(id);
        return '“' + esc(t.title) + '” in ' + (t.parent.kind === 'section' ? 'section ' : 'chapter ') + t.parent.num + ', ' + esc(t.parent.title) + ', on page ' + pg(id);
    }
    return '';
  }
  each(document.querySelectorAll('a.xref'), function (a) {
    var href = a.getAttribute('href') || '', id = href.slice(1);
    if (href.charAt(0) !== '#' || !id || !document.getElementById(id)) { errors.push('cross-reference to a missing target: ' + href); a.textContent = '[MISSING REFERENCE ' + href + ']'; return; }
    if (!targets[id]) { errors.push('cross-reference to a target with no number or title: #' + id); a.textContent = '[UNLABELLED REFERENCE #' + id + ']'; return; }
    var html = refText(id, a);
    if (!html) { errors.push('cross-reference came out empty: #' + id); a.textContent = '[EMPTY REFERENCE #' + id + ']'; return; }
    if (a.classList.contains('cap')) html = html.charAt(0).toUpperCase() + html.slice(1);
    a.innerHTML = html;
  });
  // a link written by hand must have words in it too
  each(document.querySelectorAll('a[href^="#"]'), function (a) {
    if (!a.textContent.trim()) errors.push('empty link to ' + a.getAttribute('href'));
  });

  // ---- contents
  var toc = document.getElementById('toc');
  if (toc) {
    var html = '';
    var row = function (cls, num, title, id) {
      return '<a class="' + cls + '" href="#' + id + '"><span class="n">' + num + '</span><span>' + esc(title) + '</span><span class="dots"></span>' + pg(id) + '</a>';
    };
    each(document.querySelectorAll('section[data-toc]'), function (sec) {
      if (!sec.id || !targets[sec.id]) { errors.push('a section listed in the contents has no id or no title'); return; }
      var t = targets[sec.id];
      html += row('t1', t.num || '', t.title, sec.id);
      if (t.kind !== 'chapter') return;
      each(sec.querySelectorAll('h2[id]'), function (h2) { html += row('t2', targets[h2.id].num, targets[h2.id].title, h2.id); });
    });
    toc.innerHTML = html;
  }

  // ---- page numbers
  each(document.querySelectorAll('.pg[data-ref]'), function (s) {
    var id = s.getAttribute('data-ref');
    if (!document.getElementById(id)) { errors.push('page reference to a missing target: #' + id); s.textContent = '[MISSING]'; return; }
    s.textContent = PAGES ? (PAGES[id] != null ? PAGES[id] : '??') : '–';
    if (PAGES && PAGES[id] == null) errors.push('no page number for #' + id);
  });
  // The build finds a target's page through a link to it, so a page number outside a link gets one of its own.
  each(document.querySelectorAll('.pg[data-ref]'), function (s) {
    if (s.closest('a')) return;
    var a = document.createElement('a');
    a.href = '#' + s.getAttribute('data-ref');
    s.parentNode.insertBefore(a, s);
    a.appendChild(s);
  });

  // ---- terms and numbers that must not break at their hyphen at the end of a line
  var walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT), nodes = [], re = /(WSJT-X|Wi-Fi|\b(?:Figure|Table) \d+-\d+)/;
  while (walker.nextNode()) if (re.test(walker.currentNode.data) && !walker.currentNode.parentNode.closest('script, style, svg, .nb')) nodes.push(walker.currentNode);
  nodes.forEach(function (n) {
    var frag = document.createDocumentFragment();
    n.data.split(re).forEach(function (part, i) {
      if (i % 2 === 0) { if (part) frag.appendChild(document.createTextNode(part)); return; }
      var s = document.createElement('span');
      s.className = 'nb'; s.textContent = part; frag.appendChild(s);
    });
    n.parentNode.replaceChild(frag, n);
  });

  if (errors.length && window.console) console.error('manual.js: ' + errors.join('; '));
})();
