const search = document.querySelector('#docs-search');
if (search) {
  search.closest('.search').hidden = false;
  let index;
  let generation = 0;
  search.addEventListener('input', async () => {
    const request = ++generation;
    const query = search.value.trim().toLocaleLowerCase();
    const results = document.querySelector('#search-results');
    const status = document.querySelector('#search-status');
    results.replaceChildren();
    status.textContent = '';
    if (!query) return;
    try {
      if (!index) {
        const response = await fetch(search.dataset.searchIndex);
        if (!response.ok) throw new Error('Search index unavailable');
        index = await response.json();
      }
      if (request !== generation) return;
      const terms = query.split(/\s+/);
      const matches = index.filter(page => terms.every(term => `${page.title} ${page.text}`.toLocaleLowerCase().includes(term)));
      status.textContent = `${matches.length} matching guide${matches.length === 1 ? '' : 's'}`;
      for (const page of matches) {
        const item = document.createElement('li');
        const link = document.createElement('a');
        link.href = page.url;
        link.textContent = page.title;
        item.append(link);
        results.append(item);
      }
    } catch {
      if (request === generation) status.textContent = 'Search is unavailable. Browse the guides below.';
    }
  });
}

const gallery = document.querySelector('.gallery');
if (gallery) {
  const preview = gallery.querySelector('.gallery-preview');
  const image = preview.querySelector('img');
  const caption = gallery.querySelector('figcaption span');
  const fullSize = gallery.querySelector('figcaption a');
  const views = gallery.querySelectorAll('.gallery-views a');
  let current = views[0];
  current.setAttribute('aria-current', 'true');
  for (const view of views) {
    view.addEventListener('click', event => {
      if (event.ctrlKey || event.metaKey || event.shiftKey || event.altKey) return;
      event.preventDefault();
      current.removeAttribute('aria-current');
      current = view;
      current.setAttribute('aria-current', 'true');
      preview.href = fullSize.href = image.src = view.href;
      image.alt = view.dataset.description;
      caption.textContent = view.title;
    });
  }
}
