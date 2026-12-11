const fs = require('fs');
const path = require('path');

// 加解密核心函数 (XOR 异或运算)
function yhencryptBuffer(buffer, key) {
  if (!key || !key.length) return buffer;
  const result = Buffer.alloc(buffer.length);
  for (let i = 0; i < buffer.length; i++) {
    const keyChar = key.charCodeAt(i % key.length);
    result[i] = buffer[i] ^ keyChar;
  }
  return result;
}

function processFile(srcPath, destPath, isDecrypt) {
  // 严格匹配后缀
  if (!/\.(nbres|css|html)$/i.test(srcPath)) {
    fs.copyFileSync(srcPath, destPath);
    console.log(`[复制] ${srcPath} -> ${destPath}`);
    return;
  }

  let key = path.basename(srcPath);
  if (/^index\.html/i.test(key)) {
    key = '/' + key;
  }
  const bar = key.length;
  let dkey = 0;

  const fileBuffer = fs.readFileSync(srcPath);
  const chunks = [];
  
  // 流式处理的标准块大小为 64KB
  const chunkSize = 64 * 1024; 

  for (let i = 0; i < fileBuffer.length; i += chunkSize) {
    const chunk = fileBuffer.slice(i, i + chunkSize);
    
    // 复刻原源码的 key 切片逻辑
    const ckey = key.slice(dkey, bar) + key.slice(0, dkey);
    const processedChunk = yhencryptBuffer(chunk, ckey);
    
    chunks.push(processedChunk);
    
    // 复刻原源码的 dkey 滚动逻辑
    dkey = (dkey + chunk.length) % bar;
  }

  fs.writeFileSync(destPath, Buffer.concat(chunks));
  console.log(`${isDecrypt ? '[解密]' : '[加密]'} ${srcPath} -> ${destPath}`);
}

function processDirectory(srcDir, destDir, isDecrypt) {
  function walk(currentSrcDir) {
    const items = fs.readdirSync(currentSrcDir);
    for (const item of items) {
      const srcPath = path.join(currentSrcDir, item);
      const relativePath = path.relative(srcDir, srcPath);
      const destPath = path.join(destDir, relativePath);
      
      const stat = fs.statSync(srcPath);
      if (stat.isDirectory()) {
        if (!fs.existsSync(destPath)) {
          fs.mkdirSync(destPath, { recursive: true });
        }
        walk(srcPath);
      } else {
        const destDirPath = path.dirname(destPath);
        if (!fs.existsSync(destDirPath)) {
          fs.mkdirSync(destDirPath, { recursive: true });
        }
        try {
          processFile(srcPath, destPath, isDecrypt);
        } catch (e) {
          console.error(`❌ 处理失败: ${srcPath}`, e.message);
        }
      }
    }
  }
  
  walk(srcDir);
}

// ================= 主程序入口 =================
const args = process.argv.slice(2).map(arg => arg.replace(/^["']|["']$/g, ''));

if (args.length < 3) {
  console.log(`
❌ 参数不足！必须指定模式、源路径和目标路径。
用法:
  node main.js <模式> <源路径> <目标路径>

支持单文件和整个目录。
  `);
  process.exit(1);
}

const mode = args[0].toLowerCase();
let srcPath = args[1];
let destPath = args[2];

if (mode !== 'decrypt' && mode !== 'encrypt') {
  console.error(`\n❌ 无效的模式: "${mode}"。只能使用 "decrypt" 或 "encrypt"。\n`);
  process.exit(1);
}

// 校验源路径是否存在
if (!fs.existsSync(srcPath)) {
  console.error(`\n❌ 源路径不存在: ${srcPath}\n`);
  process.exit(1);
}

// 🛡️ 防呆设计：绝对禁止源路径和目标路径完全相同
if (path.resolve(srcPath) === path.resolve(destPath)) {
  console.error(`\n❌ 错误：源路径和目标路径不能相同，这会导致文件被覆盖！\n`);
  process.exit(1);
}

const isDecrypt = mode === 'decrypt';
const stat = fs.statSync(srcPath);

if (stat.isFile()) {
  // === 处理单个文件 ===
  console.log(`\n🚀 开始${isDecrypt ? '解密' : '加密'} [单文件]...\n源文件: ${srcPath}\n目标位置: ${destPath}\n`);
  
  // 如果目标路径是一个已存在的目录，自动将文件名拼接到后面
  let finalDestPath = destPath;
  if (fs.existsSync(destPath) && fs.statSync(destPath).isDirectory()) {
    finalDestPath = path.join(destPath, path.basename(srcPath));
  } else {
    // 确保目标文件的父目录存在
    const destDirPath = path.dirname(destPath);
    if (!fs.existsSync(destDirPath)) {
      fs.mkdirSync(destDirPath, { recursive: true });
    }
  }

  try {
    processFile(srcPath, finalDestPath, isDecrypt);
    console.log(`\n✅ ${isDecrypt ? '解密' : '加密'}处理完成！文件已保存至 ${finalDestPath}\n`);
  } catch (e) {
    console.error(`❌ 处理失败:`, e.message);
  }
} else if (stat.isDirectory()) {
  // === 处理整个目录 ===
  console.log(`\n🚀 开始${isDecrypt ? '解密' : '加密'} [整个目录]...\n源目录: ${srcPath}\n目标目录: ${destPath}\n`);
  processDirectory(srcPath, destPath, isDecrypt);
  console.log(`\n✅ ${isDecrypt ? '解密' : '加密'}处理完成！文件已保存至 ${destPath}\n`);
} else {
  console.error(`\n❌ 不支持的路径类型（既不是文件也不是目录）\n`);
}