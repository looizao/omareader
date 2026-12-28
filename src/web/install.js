'use strict';

// The bookmark is for dragging; clicked here it has no article to read.
document.getElementById('bookmark').addEventListener('click', (event) => event.preventDefault());

const address = document.getElementById('address');
address.addEventListener('focus', () => address.select());
document.getElementById('copy').addEventListener('click', (event) => {
  const button = event.currentTarget;
  address.select();
  navigator.clipboard.writeText(address.value).then(() => {
    button.textContent = button.dataset.copied;
  }, () => {});
});
