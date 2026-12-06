// All ordinary resources are loose files under data/root. Font configuration
// and the explicit gallery CGs below are selected only in Chinese mode.
// Only complete paths of CGs whose replay requests bypass the Chinese suffix.
const chineseGalleryImages=new Map(GALLERY_IMAGE_MAP);
function galleryChinesePath(path) {
  const normalized=path.replace(/\\/g,'/');
  const lower=normalized.toLowerCase();
  const assets=lower.indexOf('/assets/');
  const start=lower.startsWith('assets/')?0:assets+1;
  if(start===0 && !lower.startsWith('assets/'))return null;
  if(start!==0 && !lower.slice(0,start).endsWith('/data/root/'))return null;
  const replacement=chineseGalleryImages.get(lower.slice(start));
  if(replacement===undefined)return null;
  const tail=path.slice(start).includes('\\')?replacement.replace(/\//g,'\\'):replacement;
  return path.slice(0,start)+tail;
}
