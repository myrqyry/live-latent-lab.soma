// Optional real provider Studio import qualification, with fresh browser
// context and external HTTP requests blocked. Does not edit either repo.
// Usage: node scripts/verify-overlay-kit-studio.mjs OVERLAY_KIT_DIR PLAYWRIGHT_ENTRY
import assert from 'node:assert/strict';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
import {mkdtemp} from 'node:fs/promises';
import {tmpdir} from 'node:os';
const root=resolve(process.argv[2]);
const {createServer}=await import(pathToFileURL(resolve(root,'node_modules/vite/dist/node/index.js')).href);
const {chromium}=await import(pathToFileURL(resolve(process.argv[3])).href);
const work=await mkdtemp(resolve(tmpdir(),'soma-overlay-studio.'));
console.log('Studio evidence:',work);
// Use the checked-in Chatbus version, rather than a potentially stale
// pnpm file-dependency copy. The provider source and renderer are unchanged.
const server=await createServer({root,configFile:resolve(root,'vite.config.ts'),cacheDir:work+'/vite',
 resolve:{alias:[
 {find:/^@myrqyry\/chatbus$/,replacement:resolve(root,'vendor/chatbus/src/index.ts')},
 {find:/^@myrqyry\/chatbus\/browser$/,replacement:resolve(root,'vendor/chatbus/src/browser.ts')},
 {find:/^@myrqyry\/chatbus\/kick-artwork$/,replacement:resolve(root,'vendor/chatbus/src/platforms/kick/role-svg.ts')}
 ]},optimizeDeps:{exclude:['@myrqyry/chatbus','@myrqyry/chatbus/browser','@myrqyry/chatbus/kick-artwork']},
 server:{host:'127.0.0.1',port:0},logLevel:'error'});
let browser;
try{
 await server.listen();
 browser=await chromium.launch({executablePath:process.env.BROWSER_BIN??'/usr/bin/chromium',headless:true,args:['--no-sandbox']});
 const context=await browser.newContext({viewport:{width:1280,height:900}});
 const base=server.resolvedUrls.local[0];
 await context.route('**/*',route=>route.request().url().startsWith(base)?route.continue():route.abort());
 const studio=await context.newPage();
 await studio.goto(base+'?wallStyle=ink-wash&wallColor=warm&wallSize=48&motion=orbit');
 await studio.locator('#wall-preview[data-preview-ready=true]').waitFor({state:'attached',timeout:20000});
 const frame=studio.frameLocator('#wall-preview');
 const link=await studio.locator('#wall-url').getAttribute('href');
 const params=new URL(link,base).searchParams;
 assert.equal(params.get('wallStyle'),'ink-wash');
 assert.equal(params.get('wallColor'),'warm');
 assert.equal(params.get('motion'),'orbit');
 await studio.locator('#send-burst').click();
 await frame.locator('[data-wall-item]').first().waitFor({state:'attached',timeout:10000});
 const count=await frame.locator('[data-wall-item]').count();
 await studio.screenshot({path:work+'/wall.png'});
 console.log('Wall Studio import and sample render PASS',count,'items',link);
 await studio.goto(base+'?font=28&layout=strip&names=1');
 await studio.locator('#chat-preview[data-preview-ready=true]').waitFor({state:'attached',timeout:20000});
 const chatlink=await studio.locator('#chat-url').getAttribute('href');
 const chatparams=new URL(chatlink,base).searchParams;
 assert.equal(chatparams.get('font'),'28');
 assert.equal(chatparams.get('layout'),'strip');
 await studio.locator('#send-sample').click();
 await studio.frameLocator('#chat-preview').locator('[data-message-id]').first().waitFor({state:'attached',timeout:10000});
 await studio.screenshot({path:work+'/chat.png'});
 console.log('Chat Studio import and sample render PASS',chatlink);
}finally{await browser?.close();await server.close();}
