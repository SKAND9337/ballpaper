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
