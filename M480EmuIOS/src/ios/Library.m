// 롬 목록 화면
#import "App.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

@interface LibraryViewController () <UIDocumentPickerDelegate>
@end

@implementation LibraryViewController

- (instancetype)init
{
    return [super initWithStyle:UITableViewStyleInsetGrouped];
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    self.title = @"M480 GBA";
    self.navigationController.navigationBar.prefersLargeTitles = YES;
    self.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemAdd target:self action:@selector(addRom)];
    [self.tableView registerClass:[UITableViewCell class] forCellReuseIdentifier:@"c"];
}

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    static BOOL autoplayed;
    NSString *ap = AppArgValue(@"-autoplay");
    if (ap && !autoplayed) {
        autoplayed = YES;
        NSInteger i = ap.integerValue;
        if (i >= 0 && i < (NSInteger)[RomStore shared].entries.count)
            [self play:[RomStore shared].entries[i]];
    }
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    return UIInterfaceOrientationMaskAllButUpsideDown;
}

// ------------------------------------------------------------------ table
- (NSInteger)numberOfSectionsInTableView:(UITableView *)tv { return 2; }

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)s
{
    return s == 0 ? (NSInteger)[RomStore shared].entries.count : 1;
}

- (NSString *)tableView:(UITableView *)tv titleForHeaderInSection:(NSInteger)s
{
    return s == 0 ? @"게임" : nil;
}

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)s
{
    if (s == 0)
        return [RomStore shared].entries.count
                   ? @"게임을 누르면 시작합니다. 왼쪽으로 밀면 목록에서만 지웁니다 (롬 파일은 그대로)."
                   : @"오른쪽 위 + 를 눌러 '파일' 앱에서 .gba 롬을 고르세요. 롬은 앱 안으로 복사하지 않고 그 자리에서 읽습니다.";
    return @"게임 세이브(SRAM)는 자동으로 저장됩니다. 세이브·상태 파일은 '파일' 앱 > 나의 iPhone > M480 GBA 폴더에 있습니다. "
           @"32MB 를 넘는 롬은 M480 확장 롬 매퍼로 읽습니다.";
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    UITableViewCell *c = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:nil];
    if (ip.section == 0) {
        RomEntry *e = [RomStore shared].entries[ip.row];
        c.textLabel.text = e.name.stringByDeletingPathExtension;
        double mb = e.size / 1048576.0;
        c.detailTextLabel.text = e.size > 32LL * 1024 * 1024
                                     ? [NSString stringWithFormat:@"%.0f MB · 확장 롬 (M480 매퍼)", mb]
                                     : [NSString stringWithFormat:@"%.1f MB", mb];
        c.detailTextLabel.textColor = [UIColor secondaryLabelColor];
        c.imageView.image = [UIImage systemImageNamed:@"gamecontroller.fill"];
        c.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    } else {
        c.textLabel.text = @"롬 추가하기";
        c.textLabel.textColor = self.view.tintColor;
        c.imageView.image = [UIImage systemImageNamed:@"folder.badge.plus"];
    }
    return c;
}

- (void)tableView:(UITableView *)tv didSelectRowAtIndexPath:(NSIndexPath *)ip
{
    [tv deselectRowAtIndexPath:ip animated:YES];
    if (ip.section == 0)
        [self play:[RomStore shared].entries[ip.row]];
    else
        [self addRom];
}

- (BOOL)tableView:(UITableView *)tv canEditRowAtIndexPath:(NSIndexPath *)ip { return ip.section == 0; }

- (void)tableView:(UITableView *)tv commitEditingStyle:(UITableViewCellEditingStyle)style forRowAtIndexPath:(NSIndexPath *)ip
{
    if (style != UITableViewCellEditingStyleDelete) return;
    [[RomStore shared] removeEntry:[RomStore shared].entries[ip.row]];
    [tv reloadData];
}

- (NSString *)tableView:(UITableView *)tv titleForDeleteConfirmationButtonForRowAtIndexPath:(NSIndexPath *)ip
{
    return @"목록에서 지우기";
}

// ------------------------------------------------------------------ actions
- (void)addRom
{
    UIDocumentPickerViewController *p =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeData ] asCopy:NO];
    p.delegate = self;
    p.allowsMultipleSelection = NO;
    [self presentViewController:p animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController *)picker didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *url = urls.firstObject;
    if (!url) return;
    NSString *ext = url.pathExtension.lowercaseString;
    if (![ext isEqualToString:@"gba"] && ![ext isEqualToString:@"agb"] && ![ext isEqualToString:@"bin"]) {
        [self alert:@"GBA 롬(.gba) 파일을 골라 주세요." title:@"지원하지 않는 파일"];
        return;
    }
    NSError *err = nil;
    if (![[RomStore shared] addURL:url error:&err]) {
        [self alert:err.localizedDescription title:@"추가하지 못했습니다"];
        return;
    }
    [self.tableView reloadData];
}

- (void)play:(RomEntry *)e
{
    GameViewController *g = [[GameViewController alloc] initWithEntry:e];
    g.modalPresentationStyle = UIModalPresentationFullScreen;
    [self presentViewController:g animated:YES completion:nil];
}

- (void)alert:(NSString *)msg title:(NSString *)title
{
    UIAlertController *a = [UIAlertController alertControllerWithTitle:title message:msg
                                                        preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"확인" style:UIAlertActionStyleDefault handler:nil]];
    [self presentViewController:a animated:YES completion:nil];
}
@end
