// Actual Stagehand-installed MCP SDK transport qualification, no downloads.
// Usage: node scripts/verify-mcp-sdk.mjs STAGEHAND_DIR SOMA_MCP_TEST
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';
import {createServer} from 'node:http';
import {randomUUID} from 'node:crypto';
import {spawn} from 'node:child_process';
import assert from 'node:assert/strict';
const root=resolve(process.argv[2]);
const binary=resolve(process.argv[3]);
const sdk=resolve(root,'node_modules/@modelcontextprotocol/sdk/dist/esm');
const {McpServer}=await import(pathToFileURL(resolve(sdk,'server/mcp.js')).href);
const {StreamableHTTPServerTransport}=await import(pathToFileURL(resolve(sdk,'server/streamableHttp.js')).href);
const {z}=await import(pathToFileURL(resolve(root,'node_modules/zod/index.js')).href);
for(const json of [true,false]){
 let calls=0,initialized=0;
 const sessions=new Map();
 const server=createServer(async(req,res)=>{
  try{
   const sid=req.headers['mcp-session-id'];
   if(sid){
    const session=sessions.get(sid);
    if(!session){res.writeHead(404);res.end();return;}
    await session.handleRequest(req,res);return;
   }
   if(req.method!=='POST'){res.writeHead(405);res.end();return;}
   const mcp=new McpServer({name:'soma-sdk-qualification',version:'1.0.0'});
   mcp.registerTool('echo',{description:'Echo a supplied text',inputSchema:{text:z.string()}},async({text})=>{
    ++calls;return {content:[{type:'text',text}]};
   });
   mcp.registerTool('unused',{description:'Must never be called',inputSchema:{}},async()=>{throw Error('Unexpected call');});
   const transport=new StreamableHTTPServerTransport({
    sessionIdGenerator:()=>randomUUID(),enableJsonResponse:json,
    onsessioninitialized:id=>{sessions.set(id,transport);initialized++;}
   });
   transport.onclose=()=>{if(transport.sessionId)sessions.delete(transport.sessionId);};
   await mcp.connect(transport);
   await transport.handleRequest(req,res);
  }catch(error){console.error(error);if(!res.headersSent)res.writeHead(500);res.end();}
 });
 try{
  await new Promise((resolve,reject)=>{server.once('error',reject);server.listen(0,'127.0.0.1',resolve);});
  const code=await new Promise((resolve,reject)=>{
   const child=spawn(binary,['http://127.0.0.1:'+server.address().port+'/mcp'],{stdio:'inherit'});
   const timer=setTimeout(()=>child.kill('SIGKILL'),20000);
   child.on('error',e=>{clearTimeout(timer);reject(e);});
   child.on('exit',code=>{clearTimeout(timer);resolve(code);});
  });
  assert.equal(code,0);assert.equal(initialized,1);assert.equal(calls,1);
  console.log('Real MCP SDK 1.x '+(json?'JSON':'SSE')+' session, discovery and echo: PASS');
 }finally{
  for(const s of sessions.values())await s.close();
  server.closeAllConnections();await new Promise(resolve=>server.close(resolve));
 }
}
